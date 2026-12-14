#pragma once

#include "ReconcileReport.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/Catalog.hpp"
#include "ledger/engine/Ledger.hpp"
#include "ledger/storage/PostgresStorage.hpp"
#include "support/CheckedReads.hpp"
#include "support/PostgresTestDb.hpp"

#include <cstdint>
#include <memory>

#include <gtest/gtest.h>

namespace ledger::test
{

// The PostgreSQL tests' fixture: each test gets a fresh database with the service's migrations
// applied (PostgresTestDb) and a ledger on it. Skipped when PostgreSQL is unreachable or
// LEDGER_TEST_POSTGRES=0; a failure instead when LEDGER_TEST_POSTGRES_REQUIRED=1.
class PostgresLedgerTest : public ::testing::Test
{
protected:
  void SetUp() override;
  CheckedReads reads() const noexcept;

  // Credits player `player`'s available EUR.
  void fund(std::uint64_t player, Amount amount) noexcept;
  ReconcileReport reconcile() noexcept;

  std::unique_ptr<PostgresTestDb> db_;
  std::shared_ptr<Catalog> catalog_;
  std::shared_ptr<pg::PostgresStorage> storage_;
  std::unique_ptr<Ledger> ledger_;
  std::uint64_t funded_ = 0;
};

} // namespace ledger::test
