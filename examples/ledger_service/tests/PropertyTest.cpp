#include "logic/core/ProtocolTypes.hpp"
#include "service/reconcile/IsClean.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/Scenario.hpp"
#include "support/TestAccess.hpp"

#include <cstdint>

#include <gtest/gtest.h>

using namespace ledger;
using ledger::test::MemoryLedger;

// After any sequence of business operations every invariant holds, and replays are no-ops.
TEST(Property, InvariantsHoldForRandomOperationStreams)
{
  for (std::uint32_t seed = 1; seed <= 20; ++seed)
  {
    MemoryLedger memoryLedger;
    test::Scenario scenario(memoryLedger.ledger, seed);
    const test::ScenarioStats stats = scenario.run(600);
    const ReconcileReport report    = memoryLedger.reconcile();
    ASSERT_TRUE(isClean(report)) << "seed " << seed << "\n" << test::findingsText(report);
    EXPECT_GT(test::countOf(stats.results, PostingResult::Posted), 150u) << "seed " << seed;
    // Reconciling again from the checkpoints finds nothing new and nothing wrong.
    const ReconcileReport again = memoryLedger.reconcile();
    EXPECT_TRUE(isClean(again));
    EXPECT_EQ(again.postings_checked(), 0u);
  }
}

TEST(Property, ScenarioExercisesEveryOutcome)
{
  MemoryLedger memoryLedger;
  test::Scenario scenario(memoryLedger.ledger, 42);
  const test::ScenarioStats stats = scenario.run(3000);
  EXPECT_GT(test::countOf(stats.results, PostingResult::Posted), 0u);
  EXPECT_GT(test::countOf(stats.results, PostingResult::AlreadyPosted), 0u);
  EXPECT_GT(test::countOf(stats.results, PostingResult::InsufficientFunds), 0u);
  EXPECT_TRUE(isClean(memoryLedger.reconcile()));
}
