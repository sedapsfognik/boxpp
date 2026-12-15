#include "billing/deposits/DepositApprovals.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/deposits/CentsValues.hpp"
#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/PostingVerdictConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace billing::deposits
{

namespace
{

using json = nlohmann::json;

// The approval's notifications, in its transaction (today's handler, DA:1974-1996): the player's balance and
// bonuses, and the fiscal receipt but for IBAN. The credited funds are the approved row's (today: the provider's
// `delta`, the same funds). TODO(billing): review — changed from today: today they were sent before the commit,
// so a rolled-back approval was still announced (bug B11); here they are outbox events, published after it.
std::optional<boxpp::Failure>
announce(BillingTx& tx, const BillingSettings& settings, billing_api::PspId psp, const PaymentTransactionData& approved, const PspAnswer& answer) noexcept
{
  const FundsOrZero delta    = expectValid(FundsOrZeroValidator::create(FundsOrZero::Fields{
                                             .money_type_id = approved.money_type_id(),
                                             .currency_id   = approved.currency_id(),
                                             .amount        = nonNegativeCents(approved.amount().value()),
                                        }),
                                        "FundsOrZero");
  const BalanceUpdated event = expectValid(BalanceUpdatedValidator::create(BalanceUpdated::Fields{
                                             .player_id        = approved.player_id(),
                                             .reason           = billing_api::UpdateBalanceReason::DepositApproveByPp,
                                             .transaction_uuid = approved.uuid(),
                                             .psp_id           = psp,
                                             .delta            = delta,
                                             .bonuses_updated  = true,
                                           }),
                                           "BalanceUpdated");
  if (const std::optional<boxpp::Failure> written = events::balanceUpdated(tx, settings, event))
  {
    return written;
  }
  // Fiscal receipts are not issued for IBAN (DA:1981-1982).
  if (psp == billing_api::PspId::PayplaceIban)
  {
    return std::nullopt;
  }
  const json parsed           = json::parse(answer.answer(), nullptr, false);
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
  return events::fiscalReceiptRequested(tx, settings, parsed.at("fiscal_request").dump(-1, ' ', false, json::error_handler_t::replace));
}

} // namespace

std::string approvalComment(const DepositApproveByPrm& approval) noexcept
{
  if (approval.telegram_user_id())
  {
    return "Deposit approved by Telegram user id: " + std::to_string(approval.telegram_user_id()->value());
  }
  return approval.comment() ? std::string(approval.comment()->value()) : std::string();
}

std::optional<boxpp::Failure> approveDepositByPrm(BillingService& billing, const DepositApproveByPrm& approval) noexcept
{
  const boxpp::Uuid& uuid   = approval.transaction_uuid();
  const std::string comment = approvalComment(approval);
  // TODO(billing): review — changed from today: today a process-wide mutex serialised approvals of one replica only
  // (DA:1936, bugs B9, B34); here the payment's rows are locked (latestRowLocked) for the whole approval.
  const boxpp::Outcome<PspAnswer> approved = billing.storage().write<PspAnswer>(
    [&billing, &uuid, &comment](BillingTx& tx) -> boxpp::Outcome<PspAnswer>
    {
      const boxpp::Outcome<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(uuid);
      if (!latest.ok())
      {
        return boxpp::Outcome<PspAnswer>::fail(*latest.failure);
      }
      if (!*latest.value)
      {
        return boxpp::Outcome<PspAnswer>::fail(badRequest("transaction not found by uuid: " + uuid.value()));
      }
      const billing_api::PspId psp = (*latest.value)->psp_id();
      // Only Payplace card and IBAN deposits wait for PRM (DA:1955-1960); not Apple/Google Pay.
      if (psp != billing_api::PspId::PayplaceCard && psp != billing_api::PspId::PayplaceIban)
      {
        return boxpp::Outcome<PspAnswer>::fail(badRequest("payment provider does not support deposit approval: " + billing_api::toStringStd(psp)));
      }
      PspIntegration* const integration = billing.integration(psp);
      if (!integration)
      {
        return boxpp::Outcome<PspAnswer>::fail(badRequest("can't handle payment provider: " + billing_api::toStringStd(psp)));
      }
      const boxpp::Outcome<PspAnswer> answer = integration->approveDepositByPrm(tx, uuid, comment);
      if (!answer.ok())
      {
        return answer;
      }
      const boxpp::Outcome<std::optional<PaymentTransactionData>> credited = tx.latestRow(uuid);
      if (!credited.ok())
      {
        return boxpp::Outcome<PspAnswer>::fail(*credited.failure);
      }
      if (!*credited.value)
      {
        return boxpp::Outcome<PspAnswer>::fail(internal("deposit " + uuid.value() + " has no row after its approval"));
      }
      if (const std::optional<boxpp::Failure> announced = announce(tx, billing.serviceSettings(), psp, **credited.value, *answer.value))
      {
        return boxpp::Outcome<PspAnswer>::fail(*announced);
      }
      return answer;
    });
  if (!approved.ok())
  {
    return approved.failure;
  }
  // The credit's posting, now that it is committed; what the ledger doesn't take now, chron/ledger_outbox retries.
  const PostingAnswer delivered = ledger::deliverFor(billing.storage(), billing.ledger(), uuid);
  if (delivered.verdict() != billing_api::PostingVerdict::Posted)
  {
    spdlog::warn(
      "[billing] deposit {}: the ledger didn't take the approval now ({}); the outbox retries it", uuid.value(), billing_api::toStringStd(delivered.verdict()));
  }
  return std::nullopt;
}

} // namespace billing::deposits
