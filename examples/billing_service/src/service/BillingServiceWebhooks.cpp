#include "generated/cpp/enums/PspIdConversions.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"

// The providers' webhooks: the integration of the provider the endpoint is for receives the request as
// received (PspIntegration::receiveDepositWebhook / receiveWithdrawalWebhook: the provider's signature
// first, then the webhook).

boxpp::ServiceResult<void> BillingService::depositWebhook(const billing_api::PspId psp, const boxpp::HttpRequest& request) noexcept
{
  billing::PspIntegration* const found = integration(psp);
  if (found == nullptr)
  {
    return boxpp::ServiceResult<void>::ofError(as503(billing::internal("no integration for " + billing_api::toStringStd(psp))));
  }

  return answered(found->receiveDepositWebhook(request), as400Or503);
}

boxpp::ServiceResult<void> BillingService::withdrawalWebhook(const billing_api::PspId psp, const boxpp::HttpRequest& request) noexcept
{
  billing::PspIntegration* const found = integration(psp);
  if (found == nullptr)
  {
    return boxpp::ServiceResult<void>::ofError(as503(billing::internal("no integration for " + billing_api::toStringStd(psp))));
  }

  return answered(found->receiveWithdrawalWebhook(request), as400Or503);
}
