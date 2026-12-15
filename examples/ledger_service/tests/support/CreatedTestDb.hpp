#pragma once

#include <memory>
#include <string>

namespace ledger::test
{

class PostgresTestDb;

// A fresh database, or why there is none: the server isn't there (the caller decides whether that
// skips or fails).
struct CreatedTestDb
{
  std::unique_ptr<PostgresTestDb> db = nullptr;
  std::string unavailable            = {};
};

} // namespace ledger::test
