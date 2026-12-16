#pragma once

// The one place the ledger calls sqlpp11 (and the connection pool), which throw: `work` runs inside
// a try, and what it throws becomes a StorageFailure. Everything that runs a query or reads a row
// (the query helpers, which aren't noexcept for that reason, and the lambdas handed to guarded()) is
// called only from inside a `work`.

#include "ledger/core/StorageFailures.hpp"
#include "ledger/core/StorageResult.hpp"

#include <functional>
#include <string>

namespace ledger::pg
{

// A deadlock or a serialization failure: the transaction is dead and has to be retried as a whole.
// sqlpp11 reports them (SQLSTATEs 40P01, 40001) as plain sql_errors without their SQLSTATE, so they
// are recognised by PostgreSQL's message text: "deadlock detected", "could not serialize access".
// A lock timeout (55P03, after PostgresStorage's 500 ms) is not: the account stayed busy, and the
// posting answers Unavailable at once instead of queueing again past a second.
bool retryable(const std::string& message) noexcept;

// `work`'s result, or the failure for what it threw: Duplicate for a unique violation, Retryable
// for a dead transaction, Failed for anything else.
template<class T>
StorageResult<T> guarded(const std::function<StorageResult<T>()>& work) noexcept;

// The same for work that returns no value.
StorageStatus guardedStatus(const std::function<StorageStatus()>& work) noexcept;

} // namespace ledger::pg

#include "ledger/storage/detail/SqlppBoundary.tpp"
