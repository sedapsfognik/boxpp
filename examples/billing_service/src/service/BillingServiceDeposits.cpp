#include "billing/cashier/Cashier.hpp"
#include "billing/catalog/NetDeposits.hpp"
#include "billing/deposits/DepositApprovals.hpp"
#include "billing/deposits/DepositRequests.hpp"
#include "service/BillingService.hpp"

// Deposits: the player's request (and staff's for a player), the cashier the player picks a provider
// from, a player's net deposits and PRM's approval of a held deposit (src/billing/deposits/, cashier/).

boxpp::ServiceResult<DepositStarted> BillingService::requestDeposit(const billing_api::PlayerId& player, const DepositRequest& request) noexcept
{
  return answered(billing::deposits::requestDeposit(*this, player, request, false), as400Or503);
}

boxpp::ServiceResult<DepositStarted> BillingService::requestDepositByStaff(const billing_api::PlayerId& player, const DepositRequest& request) noexcept
{
  return answered(billing::deposits::requestDeposit(*this, player, request, true), as400Or503);
}

boxpp::ServiceResult<CashierPsps> BillingService::cashierPsps(const billing_api::PlayerId& player) noexcept
{
  return answered(billing::cashier::cashierPsps(*this, player), as503);
}

boxpp::ServiceResult<NetDeposit> BillingService::netDeposit(const NetDepositQuery& query) noexcept
{
  return answered(billing::catalog::netDeposit(*this, query), as503);
}

boxpp::ServiceResult<void> BillingService::approveDepositByPrm(const DepositApproveByPrm& approval) noexcept
{
  return answered(billing::deposits::approveDepositByPrm(*this, approval), as400Or503);
}
