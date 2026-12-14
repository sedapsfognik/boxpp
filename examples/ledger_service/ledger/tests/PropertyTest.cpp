#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/reconcile/IsClean.hpp"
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
    MemoryLedger m;
    test::Scenario s(m.ledger, seed);
    const auto stats  = s.run(600);
    const auto report = m.reconcile();
    ASSERT_TRUE(isClean(report)) << "seed " << seed << "\n" << test::describe(report);
    EXPECT_GT(test::countOf(stats.results, PostingResult::Posted), 150u) << "seed " << seed;
    // Reconciling again from the checkpoints finds nothing new and nothing wrong.
    const auto again = m.reconcile();
    EXPECT_TRUE(isClean(again));
    EXPECT_EQ(again.postings_checked(), 0u);
  }
}

TEST(Property, ScenarioExercisesEveryOutcome)
{
  MemoryLedger m;
  test::Scenario s(m.ledger, 42);
  const auto stats = s.run(3000);
  EXPECT_GT(test::countOf(stats.results, PostingResult::Posted), 0u);
  EXPECT_GT(test::countOf(stats.results, PostingResult::AlreadyPosted), 0u);
  EXPECT_GT(test::countOf(stats.results, PostingResult::InsufficientFunds), 0u);
  EXPECT_TRUE(isClean(m.reconcile()));
}
