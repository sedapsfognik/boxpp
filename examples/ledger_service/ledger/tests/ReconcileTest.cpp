#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/reconcile/DefaultReconcileOptions.hpp"
#include "ledger/reconcile/IsClean.hpp"
#include "ledger/reconcile/Reconciler.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/TestAccess.hpp"
#include "support/TestAccounts.hpp"

#include <cstdint>
#include <string>

#include <gtest/gtest.h>

using namespace ledger;
using ledger::test::MemoryLedger;

namespace
{
bool has(const ReconcileReport& r, const std::string& inv) noexcept
{
  for (const auto& v : r.violations())
  {
    if (v.invariant().value() == inv)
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
  const auto first = m.reconcile();
  EXPECT_TRUE(isClean(first)) << test::describe(first);
  EXPECT_EQ(first.postings_checked(), 4u);

  m.fund(1, 1);
  const auto second = m.reconcile();
  EXPECT_TRUE(isClean(second));
  EXPECT_EQ(second.postings_checked(), 2u) << "only postings after the checkpoint";
}

TEST(Reconcile, DetectsABalanceEditedBehindTheEnginesBack)
{
  MemoryLedger m;
  m.fund(1, 100);
  const auto account = m.account(test::availableAccount(1));
  ASSERT_TRUE(account.has_value());
  m.storage->tamperBalance(account->id(), 1000);
  const auto r = m.reconcile();
  EXPECT_TRUE(has(r, "I2")) << test::describe(r);
  EXPECT_TRUE(has(r, "I9")) << "global sum no longer zero";
}

TEST(Reconcile, ChecksOwnerExistence)
{
  MemoryLedger m;
  m.fund(1, 100);
  m.fund(666, 1);
  Reconciler rec(*m.catalog, *m.storage);
  const Reconciliation reconciliation(defaultReconcileOptions(),
                                      [](OwnerType, const OwnerId& id) noexcept
                                      {
                                        return id.value() != 666;
                                      });
  const auto r = rec.run(reconciliation);
  ASSERT_EQ(r.violations().size(), 1u) << test::describe(r);
  const auto* const violation = test::modelAt(r.violations(), 0);
  ASSERT_NE(violation, nullptr);
  EXPECT_EQ(violation->invariant().value(), "I10");
}
