#pragma once

// SQL outside sqlpp11's typed API: one statement as text, or a dbmate migration file.

#include <string>

#include <boxpp/service/storage/StorageResult.hpp>
#include <sqlpp11/postgresql/connection.h>

namespace ledger::pg
{

// Runs a statement outside the typed API (DDL, savepoints, tests).
boxpp::StorageResult<void> execute(sqlpp::postgresql::connection& connection, const std::string& sql) noexcept;

// Runs the `-- migrate:up` part of a dbmate migration. For tests and local tooling; the service's
// databases are migrated by dbmate.
boxpp::StorageResult<void> applyMigrationFile(sqlpp::postgresql::connection& connection, const std::string& path) noexcept;

} // namespace ledger::pg
