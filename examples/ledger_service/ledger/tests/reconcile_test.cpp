#include "test_support.h"

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{
bool has(const ReconcileReport& r, const std::string& inv)
{
  for (const auto& v : r.violations)
  {
    if (v.invariant == inv)
    {
      return true;
    }
  }
  return false;
}
} // namespace

TEST(Reconcile, CleanLedgerAndIncrementalCheckpoints)
{
  MemoryLedger m;
  m.fund(1, 100);
  m.fund(2, 50);
  auto first = m.reconcile();
  EXPECT_TRUE(first.clean()) << test::describe(first);
  EXPECT_EQ(first.postingsChecked, 4u);

  m.fund(1, 1);
  auto second = m.reconcile();
  EXPECT_TRUE(second.clean());
  EXPECT_EQ(second.postingsChecked, 2u) << "only postings after the checkpoint";
}

TEST(Reconcile, DetectsABalanceEditedBehindTheEnginesBack)
{
  MemoryLedger m;
  m.fund(1, 100);
  auto id = m.account(playerKey(AccountType::PlayerAvailable, 1, kEur))->id;
  m.storage->tamperBalance(id, 1000);
  auto r = m.reconcile();
  EXPECT_TRUE(has(r, "I2")) << test::describe(r);
  EXPECT_TRUE(has(r, "I9")) << "global sum no longer zero";
}

TEST(Reconcile, ChecksOwnerExistence)
{
  MemoryLedger m;
  m.fund(1, 100);
  m.fund(666, 1);
  Reconciler rec(*m.catalog, *m.storage);
  ReconcileOptions opt;
  opt.ownerExists = [](OwnerType, OwnerId id)
  {
    return id != 666;
  };
  auto r = rec.run(opt);
  ASSERT_EQ(r.violations.size(), 1u) << test::describe(r);
  EXPECT_EQ(test::itemAt(r.violations, 0).invariant, "I10");
}
