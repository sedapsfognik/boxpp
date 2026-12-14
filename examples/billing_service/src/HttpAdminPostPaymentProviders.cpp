#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostPaymentProviders.hpp"

#include "billing/catalog/ProviderAdmin.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /payment_providers on `admin` (today's POST /private/payment_provider).

BOXPP_HTTP(BillingService, ProviderCreate, body)
{
  const billing::Outcome<ProviderRef> added = billing::catalog::addProvider(billing_service::app(), *body);
  return added.ok() ? Result::ok(*added.value) : billing_service::answerFailure<Result>(*added.failure);
}
