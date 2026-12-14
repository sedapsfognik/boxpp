#pragma once

#include "generated/cpp/models/core/Failure.hpp"

namespace billing_service
{

// A Failure as an endpoint's answer, its code as the Error's `code`. For an endpoint that declares
// 400 and 503: BadRequest, NotFound and ProviderFailed answer 400, Unavailable and Internal 503 (an
// endpoint that declares 404 or 502 answers those kinds itself first).
template<typename Result>
Result answerFailure(const Failure& failure) noexcept;

// For an endpoint that declares only 503: every failure answers it.
template<typename Result>
Result answerUnavailable(const Failure& failure) noexcept;

} // namespace billing_service

#include "src/glue/FailureAnswer.tpp"
