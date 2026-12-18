#include "billing/players/PlayerDirectory.hpp"
#include "billing/withdrawals/WithdrawalNotices.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/core/WithdrawalContextValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalRequestValidator.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"

namespace billing::withdrawals
{

namespace
{

bool isPayplacePayout(billing_api::PspId psp) noexcept
{
  return psp == billing_api::PspId::PayplaceIban || psp == billing_api::PspId::PayplaceCard;
}

// The request the provider gets: today's WithdrawalParameters, with its per-provider substitutions.
boxpp::ServiceResult<WithdrawalRequest> getPayoutRequest(const WithdrawalRequest& request, const BillingPlayerProfile& profile, billing_api::PspId psp) noexcept
{
  WithdrawalRequest::Fields fields = request.fields();
  // FourBillPix's document id as its pix (today's dispatch, WithdrawalAPI.cpp:1306) is done by the 4bill
  // payout itself (FourBillPayouts.cpp).
  if (isPayplacePayout(psp))
  {
    if (!profile.kyc())
    {
      return boxpp::ServiceResult<WithdrawalRequest>::ofError(
        badRequest(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData,
                   "missing KYC personal data for playerId: " + std::to_string(profile.player_id().value())));
    }

    // TODO(billing): today a KYC answer without full_name or document_id threw converting null to a
    // string (a 500); here the field goes out empty and the provider decides. Today: WithdrawalAPI.cpp:1484, 1488.
    fields.card_holder_name = profile.kyc()->full_name();
    fields.document_id      = profile.kyc()->document_id();
  }

  const boxpp::CreateResult<WithdrawalRequest> made = WithdrawalRequestValidator::create(fields);
  if (!made.model)
  {
    return boxpp::ServiceResult<WithdrawalRequest>::ofError(internal("the payout request breaks its model: " + made.error.value_or("")));
  }

  return boxpp::ServiceResult<WithdrawalRequest>::of(*made.model);
}

// The notice after a successful payout call: today's notifyBalanceUpdated per provider
// (WithdrawalAPI.cpp:1276-1677; docs/source-notes/01 §9.12).
BalanceUpdated::Fields getNotice(const PaymentTransactionData& original, const WithdrawalRequest& request, billing_api::PspId psp) noexcept
{
  const bool paidAtOnce   = psp == billing_api::PspId::Internal || psp == billing_api::PspId::InternalCrypto;
  const bool withDelta    = paidAtOnce || psp == billing_api::PspId::Test;
  const bool withContacts = psp != billing_api::PspId::InterKassa && psp != billing_api::PspId::Internal && psp != billing_api::PspId::Test;

  const billing_api::UpdateBalanceReason reason = paidAtOnce ? billing_api::UpdateBalanceReason::WithdrawalApproveByPrm
                                                  : psp == billing_api::PspId::InterKassa || psp == billing_api::PspId::Test
                                                    ? billing_api::UpdateBalanceReason::WithdrawalApproveByPp
                                                    : billing_api::UpdateBalanceReason::WithdrawalRequestApproveByPp;

  return BalanceUpdated::Fields{
    .player_id        = original.player_id(),
    .reason           = reason,
    .transaction_uuid = original.uuid(),
    .psp_id           = psp,
    .delta            = withDelta ? getDelta(original) : std::nullopt,
    .card_holder_name = withContacts ? request.card_holder_name() : std::nullopt,
    .phone_number     = withContacts ? request.phone_number() : std::nullopt,
    .crypto_wallet    = withContacts ? request.crypto_wallet() : std::nullopt,
    .bonuses_updated  = false,
  };
}

} // namespace

} // namespace billing::withdrawals

boxpp::ServiceResult<PspAnswer> BillingService::finalizeWithdrawalApproval(billing::BillingTx& tx,
                                                                           const billing::PlayerDirectory& players,
                                                                           const BillingSettings& settings,
                                                                           const billing::PspIntegrations& integrations,
                                                                           const PaymentTransactionData& approval,
                                                                           const PaymentTransactionData& original,
                                                                           const WithdrawalRequest& request,
                                                                           const std::optional<bool>& failFundsConversion,
                                                                           const std::optional<bool>& failWithdrawalPreparation) noexcept
{
  const billing_api::PspId psp = original.psp_id();

  const bool dispatched = psp == billing_api::PspId::InterKassa || psp == billing_api::PspId::FourBillPix || psp == billing_api::PspId::FourBillMercadoPago ||
                          psp == billing_api::PspId::InsideEx || psp == billing_api::PspId::Payplay || billing::withdrawals::isPayplacePayout(psp) ||
                          psp == billing_api::PspId::Internal || psp == billing_api::PspId::InternalCrypto || psp == billing_api::PspId::Test;

  billing::PspIntegration* const integration = dispatched ? billing::PspIntegration::find(integrations, psp) : nullptr;
  if (!integration)
  {
    // TODO(billing): today a std::logic_error, a 500 after the rollback; here Internal (503).
    return boxpp::ServiceResult<PspAnswer>::ofError(billing::internal("no such payment provider [" + std::to_string(billing_api::toInt(psp)) +
                                                                      "] available for transaction id: " + std::to_string(original.id().value())));
  }

  // TODO(billing): review — changed from today: the player's e-mail and KYC data come from account_service
  // (today a join on email_per_player_link and KycAidClient), so an approval waits for it and fails
  // (Unavailable) when it doesn't answer. Today: WithdrawalAPI.cpp:2537-2545, 1468-1475.
  const boxpp::ServiceResult<BillingPlayerProfile> profile = players.getProfile(original.player_id());
  if (!profile.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*profile.error);
  }

  const boxpp::ServiceResult<WithdrawalRequest> payout = billing::withdrawals::getPayoutRequest(request, *profile.value, psp);
  if (!payout.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*payout.error);
  }

  // The customer IP a provider gets is the player's at request time, kept with the request (today's
  // requestToPp["X-Real-Ip"]), not the approver's.
  const boxpp::CreateResult<WithdrawalContext> context = WithdrawalContextValidator::create({
    .request                     = *payout.value,
    .original_row                = original,
    .approval_row                = approval,
    .profile                     = *profile.value,
    .customer_ip                 = payout.value->customer_ip(),
    .fail_funds_conversion       = failFundsConversion,
    .fail_withdrawal_preparation = failWithdrawalPreparation,
  });

  if (!context.model)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(billing::internal("a WithdrawalContext breaks its model: " + context.error.value_or("")));
  }

  // TODO(billing): today the provider classes are called inside the database transaction; so are they here,
  // holding the payment's lock for the call. A payout the provider took but answered ambiguously is rolled
  // back with the approval, and the withdrawal can be approved again (bug B10); kept.
  const bool paidAtOnce = psp == billing_api::PspId::Internal || psp == billing_api::PspId::InternalCrypto;

  const boxpp::ServiceResult<PspAnswer> answer =
    paidAtOnce ? integration->approveWithdrawalByPrm(tx, *context.model) : integration->requestWithdrawal(tx, *context.model);

  if (!answer.ok())
  {
    return answer;
  }

  // TODO(billing): review — changed from today: the notice is an event in the approval's transaction; today
  // it was pushed after the commit and its failure (a player without balances) answered 500 after the
  // payout had been committed (bug B9). Today: WithdrawalAPI.cpp:1276-1289 and each provider's branch.
  // The 4bill integrations write their own BalanceUpdated in `tx` (docs/requests/fourbill.md §3); the core
  // sends it for the rest.
  const bool notifiedByPsp = psp == billing_api::PspId::FourBillPix || psp == billing_api::PspId::FourBillMercadoPago;
  if (notifiedByPsp)
  {
    return answer;
  }

  if (const std::optional<boxpp::ServiceError> noticed =
        billing::withdrawals::notifyBalanceUpdated(tx, settings, billing::withdrawals::getNotice(original, *payout.value, psp)))
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*noticed);
  }

  return answer;
}
