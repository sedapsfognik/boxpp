#pragma once

// What PostgreSQL (through sqlpp11) failed with, as a StorageFailure: the one place every storage
// tells a lost connection from a dead transaction, a duplicate key or a refused statement.

#include "generated/cpp/boxpp/StorageFailure.hpp"

#include <exception>
#include <string>

#include <string_view>

namespace boxpp
{

/// What sqlpp11 threw, as the storage failure it is, the message naming the database
/// ("postgres 'billing': …"): a broken connection Failed; a unique violation Duplicate; a deadlock or a
/// serialization failure Retryable (the transaction is dead: retried whole, it may pass); a lock timeout
/// Failed (the row stayed busy: answered at once, never queued again); any other statement error
/// Rejected; anything else (the pool) Failed.
StorageFailure postgresFailure(std::string_view database, const std::exception& error) noexcept;

/// A deadlock (40P01) or a serialization failure (40001). sqlpp11 gives only PostgreSQL's message text,
/// not the SQLSTATE: "deadlock detected", "could not serialize access".
bool deadTransaction(const std::string& message) noexcept;

/// A lock timeout (55P03): "canceling statement due to lock timeout".
bool lockTimedOut(const std::string& message) noexcept;

} // namespace boxpp
