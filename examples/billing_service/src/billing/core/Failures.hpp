#pragma once

#include "generated/cpp/enums/DepositErrorCode.hpp"
#include "generated/cpp/enums/WithdrawalErrorCode.hpp"
#include "generated/cpp/models/core/BillingFailure.hpp"

#include <string>

namespace billing
{

// The Failures billing answers, one function per kind (BillingFailureKind). A code is today's error code,
// by name; the text is what today's code said.

BillingFailure badRequest(billing_api::DepositErrorCode code, const std::string& description) noexcept;
BillingFailure badRequest(billing_api::WithdrawalErrorCode code, const std::string& description) noexcept;
/// A 400 today's code sent without a code (a bare string body, or code 0).
BillingFailure badRequest(const std::string& description) noexcept;
BillingFailure notFound(const std::string& description) noexcept;
/// The database, the ledger or account_service is down or busy: the caller may retry.
BillingFailure unavailable(const std::string& description) noexcept;
/// A provider's payout failed: `description` is its answer.
BillingFailure providerFailed(const std::string& description) noexcept;
BillingFailure internal(billing_api::DepositErrorCode code, const std::string& description) noexcept;
BillingFailure internal(billing_api::WithdrawalErrorCode code, const std::string& description) noexcept;
/// A bug, or stored data that breaks a rule.
BillingFailure internal(const std::string& description) noexcept;

} // namespace billing
