#include "billing/accounts/CardValidations.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<CardValidated> BillingService::validateCard(const billing_api::PlayerId& player, const CardValidation& validation) noexcept
{
  return answered(billing::accounts::validateCard(*this, player, validation), as400Or503);
}
