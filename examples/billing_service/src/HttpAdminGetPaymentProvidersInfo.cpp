#include "generated/cpp/service/BillingService/endpoints/HttpAdminGetPaymentProvidersInfo.hpp"

#include "billing/catalog/ProviderAdmin.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// GET /payment_providers/info on `admin` (today's POST /private/payment_providers_info).

BOXPP_HTTP(BillingService)
{
  const billing::Outcome<ProvidersInfo> info = billing::catalog::providersInfo(billing_service::app());
  return info.ok() ? Result::ok(*info.value) : billing_service::answerUnavailable<Result>(*info.failure);
}
