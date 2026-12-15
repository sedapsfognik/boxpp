#pragma once

#include "billing/core/Failures.hpp"
#include "billing/psps/PspIntegration.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>

namespace billing_service
{

template<typename Result>
Result receiveDepositWebhook(billing_api::PspId psp, const boxpp::HttpRequest& request) noexcept
{
  billing::PspIntegration* const integration = app().integration(psp);
  if (integration == nullptr)
  {
    return answerUnavailable<Result>(billing::internal("no integration for " + billing_api::toStringStd(psp)));
  }
  const std::optional<BillingFailure> failed = integration->receiveDepositWebhook(request);
  return failed ? answerFailure<Result>(*failed) : Result::ok();
}

template<typename Result>
Result receiveWithdrawalWebhook(billing_api::PspId psp, const boxpp::HttpRequest& request) noexcept
{
  billing::PspIntegration* const integration = app().integration(psp);
  if (integration == nullptr)
  {
    return answerUnavailable<Result>(billing::internal("no integration for " + billing_api::toStringStd(psp)));
  }
  const std::optional<BillingFailure> failed = integration->receiveWithdrawalWebhook(request);
  return failed ? answerFailure<Result>(*failed) : Result::ok();
}

} // namespace billing_service
