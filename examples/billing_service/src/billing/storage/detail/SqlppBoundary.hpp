#pragma once

#include "billing/core/Outcome.hpp"

#include <functional>
#include <optional>
#include <string>

namespace billing::storage
{

// The one place billing catches sqlpp11, which throws: every query of BillingTx runs inside guarded()
// or run(), and what it throws becomes a BillingFailure: Unavailable for a broken connection or a dead
// transaction (a deadlock, a lock timeout), Internal for the rest.

/// A dead transaction (deadlock, serialization failure, lock timeout): retry the whole request. sqlpp11
/// reports their SQLSTATEs only in PostgreSQL's message text.
bool retryable(const std::string& message) noexcept;

/// `work`, with what it throws turned into its BillingFailure.
std::optional<BillingFailure> guarded(const std::function<std::optional<BillingFailure>()>& work) noexcept;

/// `work` (sqlpp11 queries returning an Outcome<T>) through guarded(): what it throws becomes the
/// Outcome's BillingFailure.
template<typename T, typename Work>
Outcome<T> run(const Work& work) noexcept;

} // namespace billing::storage

#include "billing/storage/detail/SqlppBoundary.tpp"
