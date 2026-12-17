#include "billing/events/Events.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/deposits/CentsValues.hpp"
#include "psps/PspIntegration.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"
#include "storage/BillingTx.hpp"

#include <optional>
#include <string>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

// Today's POST /private/deposit/approve_by_prm (DA:1930-2000): PRM approves a Payplace card or IBAN deposit held for
// review; the provider captures it and the credit is posted and announced in the same transaction. A refusal
// answers 400, a database or the provider that failed 503.

namespace
{

// The approval's notifications, in its transaction (today's handler, DA:1974-1996): the player's balance and
// bonuses, and the fiscal receipt but for IBAN. The credited funds are the approved row's (today: the provider's
// `delta`, the same funds). TODO(billing): review — changed from today: today they were sent before the commit,
// so a rolled-back approval was still announced (bug B11); here they are outbox events, published after it.
std::optional<boxpp::ServiceError> announce(
  billing::BillingTx& tx, const BillingSettings& settings, billing_api::PspId psp, const PaymentTransactionData& approved, const PspAnswer& answer) noexcept
{
  const FundsOrZero delta    = billing::expectValid(FundsOrZeroValidator::create({
                                                      .money_type_id = approved.money_type_id(),
                                                      .currency_id   = approved.currency_id(),
                                                      .amount        = billing::deposits::nonNegativeCents(approved.amount().value()),
                                                 }),
                                                 "FundsOrZero");
  const BalanceUpdated event = billing::expectValid(BalanceUpdatedValidator::create({
                                                      .player_id        = approved.player_id(),
                                                      .reason           = billing_api::UpdateBalanceReason::DepositApproveByPp,
                                                      .transaction_uuid = approved.uuid(),
                                                      .psp_id           = psp,
                                                      .delta            = delta,
                                                      .bonuses_updated  = true,
                                                    }),
                                                    "BalanceUpdated");
  if (const std::optional<boxpp::ServiceError> written = billing::events::balanceUpdated(tx, settings, event))
  {
    return written;
  }

  // Fiscal receipts are not issued for IBAN (DA:1981-1982).
  if (psp == billing_api::PspId::PayplaceIban)
  {
    return std::nullopt;
  }

  const nlohmann::json parsed = nlohmann::json::parse(answer.answer(), nullptr, false);
  const bool hasFiscalRequest = !parsed.is_discarded() && parsed.is_object() && parsed.contains("fiscal_request") && parsed.at("fiscal_request").is_object();
  if (!hasFiscalRequest)
  {
    // TODO(billing): review — changed from today: today a missing fiscal_request was read with [] on a const json
    // (undefined behaviour, bug B30); here no receipt is requested and the approval stands.
    spdlog::error("[billing] deposit {}: the PRM approval's answer has no fiscal_request; no receipt requested", approved.uuid().value());
    return std::nullopt;
  }

  // TODO(billing): today a failed push to the fiscal queue was only logged (DA:1983-1996); here the request is
  // an outbox event in the approval's transaction, so it can't be lost.
  return billing::events::fiscalReceiptRequested(tx, settings, parsed.at("fiscal_request").dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
}

} // namespace

boxpp::ServiceResult<void> BillingService::approveDepositByPrm(const DepositApproveByPrm& approval) noexcept
{
  const boxpp::Uuid& uuid   = approval.transaction_uuid();
  const std::string comment = approvalComment(approval);
  // TODO(billing): review — changed from today: today a process-wide mutex serialised approvals of one replica only
  // (DA:1936, bugs B9, B34); here the payment's rows are locked (latestRowLocked) for the whole approval.
  const boxpp::ServiceResult<PspAnswer> approved = storage().write<PspAnswer>(
    [this, &uuid, &comment](billing::BillingTx& tx) -> boxpp::ServiceResult<PspAnswer>
    {
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(uuid);
      if (!latest.ok())
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::asServiceError(boxpp::errorOf(latest)));
      }

      if (const std::optional<boxpp::ServiceError> refused = prmApprovalRefusal(uuid, *latest.value))
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(*refused);
      }

      const billing_api::PspId psp                  = (*latest.value)->psp_id();
      billing::PspIntegration* const pspIntegration = integration(psp);
      if (!pspIntegration)
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(billing::badRequest("can't handle payment provider: " + billing_api::toStringStd(psp)));
      }

      const boxpp::ServiceResult<PspAnswer> answer = pspIntegration->approveDepositByPrm(tx, uuid, comment);
      if (!answer.ok())
      {
        return answer;
      }

      const boxpp::StorageResult<std::optional<PaymentTransactionData>> credited = tx.latestRow(uuid);
      if (!credited.ok())
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::asServiceError(boxpp::errorOf(credited)));
      }

      if (!*credited.value)
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(billing::internal("deposit " + uuid.value() + " has no row after its approval"));
      }

      if (const std::optional<boxpp::ServiceError> announced = announce(tx, settings(), psp, **credited.value, *answer.value))
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(*announced);
      }

      return answer;
    });

  // The credit's posting was delivered when the approval committed; what the ledger didn't take then, boxpp's
  // outbox retries (and logs).
  return approved.ok() ? boxpp::ServiceResult<void>::of() : boxpp::ServiceResult<void>::ofError(as400Or503(*approved.error));
}

std::string BillingService::approvalComment(const DepositApproveByPrm& approval) noexcept
{
  if (approval.telegram_user_id())
  {
    return "Deposit approved by Telegram user id: " + std::to_string(approval.telegram_user_id()->value());
  }

  return approval.comment() ? std::string(approval.comment()->value()) : std::string();
}

std::optional<boxpp::ServiceError> BillingService::prmApprovalRefusal(const boxpp::Uuid& uuid, const std::optional<PaymentTransactionData>& latest) noexcept
{
  if (!latest)
  {
    return billing::badRequest("transaction not found by uuid: " + uuid.value());
  }

  // Only Payplace card and IBAN deposits wait for PRM (DA:1955-1960); not Apple/Google Pay.
  const billing_api::PspId psp = latest->psp_id();
  if (psp != billing_api::PspId::PayplaceCard && psp != billing_api::PspId::PayplaceIban)
  {
    return billing::badRequest("payment provider does not support deposit approval: " + billing_api::toStringStd(psp));
  }

  return std::nullopt;
}
