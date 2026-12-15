#include "generated/cpp/service/BillingService/endpoints/HttpAdminPutPsps.hpp"

#include "billing/catalog/PspAdmin.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// PUT /psps on `admin` (today's PUT /private/psp).

BOXPP_HTTP(BillingService, PspUpdate body)
{
  const billing::Outcome<PspRef> updated = billing::catalog::updatePsp(billing_service::app(), *body);
  return updated.ok() ? Result::ok(*updated.value) : billing_service::answerFailure<Result>(*updated.failure);
}
