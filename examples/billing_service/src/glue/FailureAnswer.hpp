#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

namespace billing_service
{

// A BillingFailure as an endpoint's answer, its code as the Error's `code`. For an endpoint that declares
// 400 and 503: BadRequest, NotFound and ProviderFailed answer 400, Unavailable and Internal 503 (an
// endpoint that declares 404 or 502 answers those kinds itself first).
template<typename Result>
Result answerFailure(const BillingFailure& failure) noexcept;

// For an endpoint that declares only 503: every failure answers it.
template<typename Result>
Result answerUnavailable(const BillingFailure& failure) noexcept;

} // namespace billing_service

#include "src/glue/FailureAnswer.tpp"
