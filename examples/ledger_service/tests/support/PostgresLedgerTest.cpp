#include "support/PostgresLedgerTest.hpp"

#include "ledger/operations/chart/StandardCatalog.hpp"
#include "ledger/reconcile/Reconciler.hpp"
#include "support/Fund.hpp"
#include "support/PostgresSettings.hpp"
#include "support/TestAccounts.hpp"
#include "support/TestOptions.hpp"
#include "support/TestReconcileOptions.hpp"

#include <string>
#include <utility>

namespace ledger::test
{

void PostgresLedgerTest::SetUp()
{
  if (!postgresEnabled())
  {
    GTEST_SKIP() << "LEDGER_TEST_POSTGRES=0";
  }

  CreatedTestDb created = PostgresTestDb::create();
  if (!created.db)
  {
    // In the image's tester stage the database is required: a skip there would pass the build untested.
    if (postgresRequired())
    {
      FAIL() << "PostgreSQL required (LEDGER_TEST_POSTGRES_REQUIRED=1) but not available: " << created.unavailable;
    }

    GTEST_SKIP() << "PostgreSQL not available: " << created.unavailable;
  }

  db_ = std::move(created.db);
  ASSERT_FALSE(db_->failure()) << db_->failure()->message().value();
  catalog_ = chart::standardCatalog();
  storage_ = db_->storage();
  ledger_  = std::make_unique<Ledger>(catalog_, storage_, testOptions(20));
}

CheckedReads PostgresLedgerTest::reads() const noexcept
{
  return CheckedReads{*ledger_};
}

void PostgresLedgerTest::fund(const std::uint64_t player, const std::int64_t amount) noexcept
{
  test::fund(*ledger_, availableAccount(player), amount, "fund:" + std::to_string(player) + ":" + std::to_string(++funded_));
}

ReconcileReport PostgresLedgerTest::reconcile() noexcept
{
  Reconciler reconciler(*catalog_, *storage_, *storage_);
  return reconciler.run(testReconcileOptions());
}

} // namespace ledger::test
