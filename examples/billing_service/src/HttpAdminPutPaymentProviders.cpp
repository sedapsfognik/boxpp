#include "generated/cpp/service/BillingService/endpoints/HttpAdminPutPaymentProviders.hpp"

#include "billing/catalog/ProviderAdmin.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// PUT /payment_providers on `admin` (today's PUT /private/payment_provider).

BOXPP_HTTP(BillingService, ProviderUpdate, body)
{
  const billing::Outcome<ProviderRef> updated = billing::catalog::updateProvider(billing_service::app(), *body);
  return updated.ok() ? Result::ok(*updated.value) : billing_service::answerFailure<Result>(*updated.failure);
}
