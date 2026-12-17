#include "billing/accounts/CardMasks.hpp"

#include "service/BillingService.hpp"

boxpp::ServiceResult<CardMasks> BillingService::cardMasks(const billing_api::PlayerId& player) noexcept
{
  return answered(billing::accounts::cardMasks(*this, player), as503);
}
