#pragma once

#include "generated/cpp/boxpp/Failure.hpp"
#include "generated/cpp/enums/DepositErrorCode.hpp"
#include "generated/cpp/enums/WithdrawalErrorCode.hpp"

#include <string>

#include <boxpp/service/Failures.hpp>

namespace billing
{

// The failures billing answers (boxpp::Failure): boxpp's builders, and the ones whose code is today's
// error code (a DepositErrorCode or a WithdrawalErrorCode, by name). The text is what today's code said.

using boxpp::badGateway;
using boxpp::badRequest;
using boxpp::internal;
using boxpp::notFound;
using boxpp::unavailable;

/// BadRequest with today's deposit error code.
boxpp::Failure badRequest(billing_api::DepositErrorCode code, const std::string& message) noexcept;
/// BadRequest with today's withdrawal error code.
boxpp::Failure badRequest(billing_api::WithdrawalErrorCode code, const std::string& message) noexcept;
/// Internal with today's deposit error code: a bug, or stored data that breaks a rule.
boxpp::Failure internal(billing_api::DepositErrorCode code, const std::string& message) noexcept;
/// Internal with today's withdrawal error code.
boxpp::Failure internal(billing_api::WithdrawalErrorCode code, const std::string& message) noexcept;

} // namespace billing
