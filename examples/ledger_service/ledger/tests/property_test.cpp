#include "scenario.h"

#include <gtest/gtest.h>

using namespace ledger;
using ledger::test::MemoryLedger;

// After any sequence of business operations every invariant holds, and replays are no-ops.
TEST(Property, InvariantsHoldForRandomOperationStreams)
{
  for (std::uint32_t seed = 1; seed <= 20; ++seed)
  {
    MemoryLedger m;
    test::Scenario s(m.ledger, seed);
    auto stats  = s.run(600);
    auto report = m.reconcile();
    ASSERT_TRUE(report.clean()) << "seed " << seed << "\n" << test::describe(report);
    EXPECT_GT(test::countOf(stats.results, PostingResult::Posted), 150) << "seed " << seed;
    // Reconciling again from the checkpoints finds nothing new and nothing wrong.
    auto again = m.reconcile();
    EXPECT_TRUE(again.clean());
    EXPECT_EQ(again.postingsChecked, 0u);
  }
}

TEST(Property, ScenarioExercisesEveryOutcome)
{
  MemoryLedger m;
  test::Scenario s(m.ledger, 42);
  auto stats = s.run(3000);
  EXPECT_GT(test::countOf(stats.results, PostingResult::Posted), 0);
  EXPECT_GT(test::countOf(stats.results, PostingResult::AlreadyPosted), 0);
  EXPECT_GT(test::countOf(stats.results, PostingResult::InsufficientFunds), 0);
  EXPECT_TRUE(m.reconcile().clean());
}
