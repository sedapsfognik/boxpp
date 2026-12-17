#include "billing/cashier/Cashier.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<CashierPsps> BillingService::cashierPsps(const billing_api::PlayerId& player) noexcept
{
  return answered(billing::cashier::cashierPsps(*this, player), as503);
}
