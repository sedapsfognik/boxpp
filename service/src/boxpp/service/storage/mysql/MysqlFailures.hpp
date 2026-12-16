#pragma once

// What MySQL (through sqlpp11) failed with, as a StorageFailure: the one place a storage tells a lost
// connection from a deadlock, a duplicate key or a refused statement. sqlpp11's MySQL connector throws a
// plain sqlpp::exception with the server's text, so the kind comes from the connection's last error
// (mysql_errno).

#include "generated/cpp/boxpp/StorageFailure.hpp"

#include <exception>

#include <sqlpp11/mysql/connection.h>

#include <string_view>

namespace boxpp
{

/// What sqlpp11 threw on `connection`, as the storage failure it is, the message naming the database
/// ("mysql 'audit': …"): a duplicate key Duplicate; a deadlock Retryable (the transaction is dead:
/// retried whole, it may pass); a lock wait timeout Failed (the row stayed busy); a client error (a lost
/// or refused connection) Failed; any other server error Rejected; no MySQL error at all (sqlpp11's own
/// refusal) Failed.
StorageFailure mysqlFailure(std::string_view database, sqlpp::mysql::connection& connection, const std::exception& error) noexcept;

} // namespace boxpp
