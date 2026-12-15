#include "billing/deposits/DepositApprovals.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/deposits/CentsValues.hpp"
#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/storage/PaymentRows.hpp"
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
std::optional<BillingFailure> announce(
  BillingTx& tx, const BillingSettings& settings, billing_api::PspId provider, const PaymentTransactionData& approved, const ProviderAnswer& answer) noexcept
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
                                             .psp_id           = provider,
                                             .delta            = delta,
                                             .bonuses_updated  = true,
                                           }),
                                           "BalanceUpdated");
  if (const std::optional<BillingFailure> written = events::balanceUpdated(tx, settings, event))
  {
    return written;
  }
  // Fiscal receipts are not issued for IBAN (DA:1981-1982).
  if (provider == billing_api::PspId::PayplaceIban)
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

std::optional<BillingFailure> approveDepositByPrm(Billing& billing, const DepositApproveByPrm& approval) noexcept
{
  const boxpp::Uuid& uuid   = approval.transaction_uuid();
  const std::string comment = approvalComment(approval);
  // TODO(billing): review — changed from today: today a process-wide mutex serialised approvals of one replica only
  // (DA:1936, bugs B9, B34); here the payment's rows are locked (latestRowLocked) for the whole approval.
  const Outcome<ProviderAnswer> approved = billing.storage().write<ProviderAnswer>(
    [&billing, &uuid, &comment](BillingTx& tx) -> Outcome<ProviderAnswer>
    {
      const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, uuid);
      if (!latest.ok())
      {
        return Outcome<ProviderAnswer>::fail(*latest.failure);
      }
      if (!*latest.value)
      {
        return Outcome<ProviderAnswer>::fail(badRequest("transaction not found by uuid: " + uuid.value()));
      }
      const billing_api::PspId provider = (*latest.value)->psp_id();
      // Only Payplace card and IBAN deposits wait for PRM (DA:1955-1960); not Apple/Google Pay.
      if (provider != billing_api::PspId::PayplaceCard && provider != billing_api::PspId::PayplaceIban)
      {
        return Outcome<ProviderAnswer>::fail(badRequest("payment provider does not support deposit approval: " + billing_api::toStringStd(provider)));
      }
      ProviderIntegration* const integration = billing.integration(provider);
      if (!integration)
      {
        return Outcome<ProviderAnswer>::fail(badRequest("can't handle payment provider: " + billing_api::toStringStd(provider)));
      }
      const Outcome<ProviderAnswer> answer = integration->approveDepositByPrm(tx, uuid, comment);
      if (!answer.ok())
      {
        return answer;
      }
      const Outcome<std::optional<PaymentTransactionData>> credited = storage::latestRow(tx, uuid);
      if (!credited.ok())
      {
        return Outcome<ProviderAnswer>::fail(*credited.failure);
      }
      if (!*credited.value)
      {
        return Outcome<ProviderAnswer>::fail(internal("deposit " + uuid.value() + " has no row after its approval"));
      }
      if (const std::optional<BillingFailure> announced = announce(tx, billing.settings(), provider, **credited.value, *answer.value))
      {
        return Outcome<ProviderAnswer>::fail(*announced);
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
