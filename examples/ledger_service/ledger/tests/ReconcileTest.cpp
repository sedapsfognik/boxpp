#include "ledger/core/AsCents.hpp"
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
// Whether the report found invariant `invariant` violated.
bool hasViolation(const ReconcileReport& report, const std::string& invariant) noexcept
{
  for (const Violation& violation : report.violations())
  {
    if (violation.invariant().value() == invariant)
    {
      return true;
    }
  }
  return false;
}
} // namespace

TEST(Reconcile, CleanLedgerAndIncrementalCheckpoints)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 100);
  memoryLedger.fund(2, 50);
  const ReconcileReport first = memoryLedger.reconcile();
  EXPECT_TRUE(isClean(first)) << test::findingsText(first);
  EXPECT_EQ(first.postings_checked(), 4u);

  memoryLedger.fund(1, 1);
  const ReconcileReport second = memoryLedger.reconcile();
  EXPECT_TRUE(isClean(second));
  EXPECT_EQ(second.postings_checked(), 2u) << "only postings after the checkpoint";
}

TEST(Reconcile, DetectsABalanceEditedBehindTheEnginesBack)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 100);
  const std::optional<AccountData> account = memoryLedger.account(test::availableAccount(1));
  ASSERT_TRUE(account.has_value());
  memoryLedger.storage->tamperBalance(account->id(), asCents(1000));
  const ReconcileReport report = memoryLedger.reconcile();
  EXPECT_TRUE(hasViolation(report, "I2")) << test::findingsText(report);
  EXPECT_TRUE(hasViolation(report, "I9")) << "global sum no longer zero";
}

TEST(Reconcile, ChecksOwnerExistence)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 100);
  memoryLedger.fund(666, 1);
  Reconciler reconciler(*memoryLedger.catalog, *memoryLedger.storage, *memoryLedger.storage);
  const Reconciliation reconciliation(defaultReconcileOptions(),
                                      [](OwnerType, const OwnerId& id) noexcept
                                      {
                                        return id.value() != 666;
                                      });
  const ReconcileReport report = reconciler.run(reconciliation);
  ASSERT_EQ(report.violations().size(), 1u) << test::findingsText(report);
  const Violation* const violation = test::modelAt(report.violations(), 0);
  ASSERT_NE(violation, nullptr);
  EXPECT_EQ(violation->invariant().value(), "I10");
}
