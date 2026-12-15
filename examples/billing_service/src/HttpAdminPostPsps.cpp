#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostPsps.hpp"

#include "billing/catalog/PspAdmin.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /psps on `admin` (today's POST /private/psp).

BOXPP_HTTP(BillingService, PspCreate body)
{
  const billing::Outcome<PspRef> added = billing::catalog::addPsp(billing_service::app(), *body);
  return added.ok() ? Result::ok(*added.value) : billing_service::answerFailure<Result>(*added.failure);
}
