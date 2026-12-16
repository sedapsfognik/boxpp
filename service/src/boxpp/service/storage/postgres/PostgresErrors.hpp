#pragma once

// What PostgreSQL (through sqlpp11) failed with, as a StorageError: the one place every storage
// tells a lost connection from a dead transaction, a duplicate key or a refused statement.

#include "generated/cpp/boxpp/StorageError.hpp"

#include <exception>
#include <string>

#include <string_view>

namespace boxpp
{

/// What sqlpp11 threw, as the storage failure it is, the message naming the database
/// ("postgres 'billing': …"): a broken or terminated connection Unavailable; a unique violation Duplicate; a deadlock or a
/// serialization failure Retryable (the transaction is dead: retried whole, it may pass); a lock timeout
/// Unavailable (the row stayed busy: answered at once, never queued again); any other statement error
/// Rejected; anything else (the pool) Unavailable.
StorageError postgresError(std::string_view database, const std::exception& error) noexcept;

/// A deadlock (40P01) or a serialization failure (40001). sqlpp11 gives only PostgreSQL's message text,
/// not the SQLSTATE: "deadlock detected", "could not serialize access".
bool deadTransaction(const std::string& message) noexcept;

/// A lock timeout (55P03): "canceling statement due to lock timeout".
bool lockTimedOut(const std::string& message) noexcept;

/// A connection the server ended (57P01 and its kin: "terminating connection due to administrator
/// command") or that libpq lost ("server closed the connection unexpectedly", over SSL "SSL connection has
/// been closed unexpectedly", "could not receive data from server"). sqlpp11 throws these as a plain
/// sql_error, not a broken_connection.
bool lostConnection(const std::string& message) noexcept;

/// The type of a statement that failed with PostgreSQL's error code `sqlState`, for code that reads it
/// (libpq's PG_DIAG_SQLSTATE: the outbox store): 23505 Duplicate; 40P01, 40001 Retryable; 55P03 (a lock
/// timeout) and the connection classes 08 and 57 Unavailable; anything else Rejected.
StorageErrorType postgresErrorType(std::string_view sqlState) noexcept;

} // namespace boxpp
