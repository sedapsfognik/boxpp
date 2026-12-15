#include "billing/withdrawals/ApproveWithdrawalLegacy.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/storage/BillingTx.hpp"
#include "billing/withdrawals/RealIpRule.hpp"
#include "billing/withdrawals/Transitions.hpp"
#include "billing/withdrawals/WithdrawalRows.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/FundsValidator.hpp"
#include "generated/cpp/models/PspAnswerValidator.hpp"
#include "generated/cpp/models/core/WithdrawalContextValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalRequestValidator.hpp"

#include <string>

#include <nlohmann/json.hpp>

namespace billing::withdrawals
{

namespace
{

// Today's getWithdrawalParameters (WithdrawalAPI.cpp:2502-2528): the original row's player, provider,
// method and money; no requisites (account ""). The IP is the approver's.
boxpp::Outcome<WithdrawalRequest> requestOfRowAlone(const PaymentTransactionData& original, const std::optional<billing_api::IpAddress>& approverIp) noexcept
{
  const std::optional<billing_api::PositiveCents> amount = billing_api::PositiveCents::create(original.amount().value()).value;
  if (!amount)
  {
    return boxpp::Outcome<WithdrawalRequest>::fail(internal("withdrawal " + original.uuid().value() + ": its amount is not positive"));
  }
  const Funds funds                                 = expectValid(FundsValidator::create(Funds::Fields{
                                                                    .money_type_id = original.money_type_id(),
                                                                    .currency_id   = original.currency_id(),
                                                                    .amount        = *amount,
                                  }),
                                  "Funds");
  const boxpp::CreateResult<WithdrawalRequest> made = WithdrawalRequestValidator::create(WithdrawalRequest::Fields{
    .funds             = funds,
    .psp_id            = original.psp_id(),
    .payment_method_id = original.player_payment_method_id(),
    .customer_ip       = approverIp,
  });
  if (!made.model)
  {
    return boxpp::Outcome<WithdrawalRequest>::fail(internal("the payout request breaks its model: " + made.error.value_or("")));
  }
  return boxpp::Outcome<WithdrawalRequest>::of(*made.model);
}

// Whether a provider's answer is empty (json_t::empty(): null, {} or []).
bool isEmptyAnswer(const PspAnswer& answer) noexcept
{
  const nlohmann::json parsed = nlohmann::json::parse(answer.answer(), nullptr, false);
  return parsed.is_discarded() || parsed.empty();
}

boxpp::Outcome<PspAnswer> payOut(BillingTx& tx,
                                 const BillingService& billing,
                                 const PaymentTransactionData& approval,
                                 const PaymentTransactionData& original,
                                 const WithdrawalApprove& request) noexcept
{
  const billing_api::PspId psp = original.psp_id();
  if (psp == billing_api::PspId::InternalCrypto)
  {
    // TODO(billing): the legacy approval of InternalCrypto records the approval and stops: no payout rows,
    // the money stays pending until someone cancels it (bug B15); kept. Today: WithdrawalAPI.cpp:1190-1195.
    return boxpp::Outcome<PspAnswer>::of(expectValid(PspAnswerValidator::create(std::string("{}")), "PspAnswer"));
  }
  PspIntegration* const integration = psp == billing_api::PspId::InterKassa || psp == billing_api::PspId::Test ? billing.integration(psp) : nullptr;
  if (!integration)
  {
    // TODO(billing): today a std::logic_error, a 500 after the rollback; here Internal (503).
    return boxpp::Outcome<PspAnswer>::fail(internal("no such payment provider [" + std::to_string(billing_api::toInt(psp)) +
                                                    "] available for transaction id: " + std::to_string(original.id().value())));
  }
  // TODO(billing): the legacy InterKassa payout gets the approver's IP, not the player's (V2 sends the
  // player's); kept. Today: WithdrawalAPI.cpp:1146.
  const boxpp::Outcome<WithdrawalRequest> payout = requestOfRowAlone(original, request.customer_ip());
  if (!payout.ok())
  {
    return boxpp::Outcome<PspAnswer>::fail(*payout.failure);
  }
  // TODO(billing): review — changed from today: the context carries account_service's profile, so the
  // legacy approval waits for account_service too (today it read nothing about the player).
  const boxpp::Outcome<BillingPlayerProfile> profile = billing.players().profile(original.player_id());
  if (!profile.ok())
  {
    return boxpp::Outcome<PspAnswer>::fail(*profile.failure);
  }
  const boxpp::CreateResult<WithdrawalContext> context = WithdrawalContextValidator::create(WithdrawalContext::Fields{
    .request                     = *payout.value,
    .original_row                = original,
    .approval_row                = approval,
    .profile                     = *profile.value,
    .customer_ip                 = request.customer_ip(),
    .fail_funds_conversion       = request.fail_funds_conversion(),
    .fail_withdrawal_preparation = request.fail_withdrawal_preparation(),
  });
  if (!context.model)
  {
    return boxpp::Outcome<PspAnswer>::fail(internal("a WithdrawalContext breaks its model: " + context.error.value_or("")));
  }
  const boxpp::Outcome<PspAnswer> answer = integration->requestWithdrawal(tx, *context.model);
  if (answer.ok() && psp == billing_api::PspId::InterKassa && isEmptyAnswer(*answer.value))
  {
    return boxpp::Outcome<PspAnswer>::fail(badGateway("empty withdrawal response from payment provider"));
  }
  return answer;
}

} // namespace

boxpp::Outcome<PspAnswer> approveWithdrawalLegacy(const BillingService& billing, const WithdrawalApprove& request) noexcept
{
  if (const std::optional<boxpp::Failure> noIp = checkRealIp(billing.serviceSettings(), request.customer_ip()))
  {
    return boxpp::Outcome<PspAnswer>::fail(*noIp);
  }
  const boxpp::Uuid& uuid              = request.withdrawal_request_uuid();
  const std::string response           = request.comment() ? std::string(request.comment()->value()) : std::string();
  const boxpp::Outcome<PspAnswer> paid = billing.storage().write<PspAnswer>(
    [&billing, &request, &uuid, &response](BillingTx& tx) -> boxpp::Outcome<PspAnswer>
    {
      const boxpp::Outcome<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(uuid);
      if (!latest.ok())
      {
        return boxpp::Outcome<PspAnswer>::fail(*latest.failure);
      }
      if (!*latest.value)
      {
        return boxpp::Outcome<PspAnswer>::fail(
          badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
      }
      if (const std::optional<boxpp::Failure> refused = checkTransition(billing_api::TransactionType::WithdrawalApprovedByPrm, *latest.value))
      {
        return boxpp::Outcome<PspAnswer>::fail(*refused);
      }
      const boxpp::Outcome<std::optional<PaymentTransactionData>> original = tx.firstRowOfType(uuid, billing_api::TransactionType::WithdrawalRequestedByPlayer);
      if (!original.ok())
      {
        return boxpp::Outcome<PspAnswer>::fail(*original.failure);
      }
      if (!*original.value)
      {
        return boxpp::Outcome<PspAnswer>::fail(
          badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "original withdrawal request not found"));
      }
      // TODO(billing): the legacy approval row has no fee (V2 copies the latest row's); kept. Today:
      // WithdrawalAPI.cpp:1094-1098.
      const boxpp::Outcome<NewPaymentTransactionData> row = decisionRow(**latest.value, billing_api::TransactionType::WithdrawalApprovedByPrm, 0, 0, response);
      if (!row.ok())
      {
        return boxpp::Outcome<PspAnswer>::fail(*row.failure);
      }
      const boxpp::Outcome<PaymentTransactionData> approval = payments::record(tx, billing.serviceSettings(), *row.value);
      if (!approval.ok())
      {
        return boxpp::Outcome<PspAnswer>::fail(*approval.failure);
      }
      return payOut(tx, billing, *approval.value, **original.value, request);
    });
  if (paid.ok())
  {
    ledger::deliverFor(billing.storage(), billing.ledger(), uuid);
  }
  return paid;
}

} // namespace billing::withdrawals
