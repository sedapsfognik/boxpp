#include "billing/withdrawals/ApproveWithdrawal.hpp"
#include "billing/withdrawals/ApproveWithdrawalLegacy.hpp"
#include "billing/withdrawals/CancelByPlayer.hpp"
#include "billing/withdrawals/CancelByPrm.hpp"
#include "billing/withdrawals/DeclineWithdrawal.hpp"
#include "billing/withdrawals/RequestWithdrawal.hpp"
#include "billing/withdrawals/RequestWithdrawalLegacy.hpp"
#include "billing/withdrawals/RiskReview.hpp"
#include "billing/withdrawals/WithdrawalHintsFlow.hpp"
#include "service/BillingService.hpp"

// Withdrawals: the player's request, hints and cancel; staff's risk review, approval (the provider's
// payout: a failed one answers 502), decline and cancel (src/billing/withdrawals/).

boxpp::ServiceResult<WithdrawalStarted> BillingService::requestWithdrawal(const billing_api::PlayerId& player, const WithdrawalRequest& request) noexcept
{
  return answered(billing::withdrawals::requestWithdrawal(*this, player, request), as400Or503);
}

boxpp::ServiceResult<WithdrawalsStarted> BillingService::requestWithdrawalLegacy(const billing_api::PlayerId& player,
                                                                                 const WithdrawalRequestV1& request) noexcept
{
  return answered(billing::withdrawals::requestWithdrawalLegacy(*this, player, request), as400Or503);
}

boxpp::ServiceResult<WithdrawalHints> BillingService::withdrawalHints(const billing_api::PlayerId& player, const WithdrawalHintsRequest& request) noexcept
{
  return answered(billing::withdrawals::withdrawalHints(*this, player, request), as400Or503);
}

boxpp::ServiceResult<void> BillingService::cancelWithdrawalByPlayer(const billing_api::PlayerId& player, const WithdrawalCancelByPlayer& request) noexcept
{
  return answered(billing::withdrawals::cancelWithdrawalByPlayer(*this, player, request), as400Or503);
}

boxpp::ServiceResult<PspAnswer> BillingService::riskReview(const WithdrawalRiskReview& review) noexcept
{
  return answered(billing::withdrawals::reviewWithdrawal(*this, review), as400Or502Or503);
}

boxpp::ServiceResult<PspAnswer> BillingService::approveWithdrawal(const WithdrawalApprove& approval) noexcept
{
  return answered(billing::withdrawals::approveWithdrawal(*this, approval), as400Or502Or503);
}

boxpp::ServiceResult<PspAnswer> BillingService::approveWithdrawalLegacy(const WithdrawalApprove& approval) noexcept
{
  return answered(billing::withdrawals::approveWithdrawalLegacy(*this, approval), as400Or502Or503);
}

boxpp::ServiceResult<TerminalDecision> BillingService::declineWithdrawal(const WithdrawalDecision& decision) noexcept
{
  return answered(billing::withdrawals::declineWithdrawal(*this, decision), as400Or503);
}

boxpp::ServiceResult<void> BillingService::cancelWithdrawalByPrm(const WithdrawalDecision& decision) noexcept
{
  return answered(billing::withdrawals::cancelWithdrawalByPrm(*this, decision), as400Or503);
}
