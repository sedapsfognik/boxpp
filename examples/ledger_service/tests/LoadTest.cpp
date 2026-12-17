// Load tests of the engine: operations a second against a real PostgreSQL, by the number of threads
// posting at once, each thread on its own connection as a service's request thread is. No HTTP:
// The service's HTTP load test is k6's, tests/load/ (in the cluster). Skipped unless LEDGER_LOAD_TEST=1
// (support/LoadSettings.hpp).

#include "support/Load.hpp"

#include "CasinoBetPlacedValidator.hpp"
#include "PokerBoughtInValidator.hpp"
#include "PokerHandNetsSettledValidator.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"
#include "storage/engine/Ledger.hpp"
#include "support/Fund.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/LoadRequests.hpp"
#include "support/LoadRun.hpp"
#include "support/LoadSettings.hpp"
#include "support/PostgresLedgerTest.hpp"
#include "support/TestAccounts.hpp"
#include "support/TestValues.hpp"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

using namespace ledger;
using ledger::test::Load;
using ledger::test::LoadStep;
using ledger::test::Measured;
using ledger::test::PostgresLedgerTest;

namespace
{

LoadStep stepOf(const PostingOutcome& outcome) noexcept
{
  const bool posted = outcome.result() == PostingResult::Posted;
  return {
    .posted = posted ? 1u : 0u,
    .failed = posted ? 0u : 1u,
    .error  = posted ? std::string() : ledger_api::toStringStd(outcome.result()) + ": " + test::refusalWords(outcome),
  };
}

class LoadTest : public PostgresLedgerTest
{
protected:
  void SetUp() override
  {
    if (!test::loadTestsEnabled())
    {
      GTEST_SKIP() << "LEDGER_LOAD_TEST is not 1";
    }

    PostgresLedgerTest::SetUp();
  }

  // Funds players first..first+count-1 with kLoadFunding each, 32 threads at a time.
  void fundPlayers(const std::uint64_t first, const std::uint64_t count) noexcept
  {
    std::atomic<std::uint64_t> next{first};
    std::vector<std::thread> threads;
    for (std::uint32_t thread = 0; thread < 32; ++thread)
    {
      threads.emplace_back(
        [this, &next, first, count]() noexcept
        {
          for (std::uint64_t player = next++; player < first + count; player = next++)
          {
            test::fund(*ledger_, test::availableAccount(player), test::kLoadFunding, "load-fund:" + std::to_string(player));
          }
        });
    }

    for (std::thread& thread : threads)
    {
      thread.join();
    }
  }

  // One-cent bets by random casino players, all at one aggregator: its rounds spread over its
  // clearing account's shards.
  Load casinoBets(const std::string& name, const std::uint32_t threads) noexcept
  {
    return {
      .name    = name,
      .threads = threads,
      .call =
        [this](const std::uint32_t thread, std::uint64_t) noexcept
      {
        const std::uint64_t id     = nextId_++;
        const std::uint64_t player = (id * 2654435761u + thread) % test::kLoadCasinoPlayers + 1;
        return stepOf(
          ledger_->post(LedgerService::planCasinoBetPlaced(test::request<CasinoBetPlacedValidator>(test::casinoBetJson(player, "agg", std::to_string(id))))));
      },
    };
  }

  // Seats six funded players at each of `tables` tables.
  void seatTables(const std::uint32_t tables) noexcept
  {
    fundPlayers(test::kLoadPokerPlayersFrom, tables * test::kLoadSeats);
    for (std::uint32_t table = 0; table < tables; ++table)
    {
      for (std::uint64_t seat = 0; seat < test::kLoadSeats; ++seat)
      {
        const PostingOutcome seated = ledger_->post(LedgerService::planPokerBoughtIn(test::request<PokerBoughtInValidator>(test::buyInJson(table, seat))));
        ASSERT_EQ(seated.result(), PostingResult::Posted) << test::refusalWords(seated);
      }
    }
  }

  // Hands at the thread's own table (a table plays one hand at a time); the rake goes to 16 shards.
  Load pokerHands(const std::string& name, const std::uint32_t threads) noexcept
  {
    return {
      .name    = name,
      .threads = threads,
      .call =
        [this](const std::uint32_t thread, const std::uint64_t n) noexcept
      {
        const std::string handId = "h" + std::to_string(nextId_++);
        return stepOf(ledger_->post(
          LedgerService::planPokerHandNetsSettled(test::request<PokerHandNetsSettledValidator>(test::handJson(thread, handId, n % test::kLoadSeats)))));
      },
    };
  }

  std::atomic<std::uint64_t> nextId_{1};
};

} // namespace

TEST_F(LoadTest, CasinoBetsAtOneAggregator)
{
  fundPlayers(1, test::kLoadCasinoPlayers);
  for (const std::uint32_t threads : test::threadCounts())
  {
    for (const Measured& measured : test::runTogether({casinoBets("engine: casino bets, 1 aggregator", threads)}, test::loadSeconds()))
    {
      test::report(measured);
      EXPECT_GT(measured.posted, 0u);
    }
  }
}

TEST_F(LoadTest, PokerHands)
{
  seatTables(test::mostThreads());
  for (const std::uint32_t threads : test::threadCounts())
  {
    for (const Measured& measured : test::runTogether({pokerHands("engine: poker hands (6 players)", threads)}, test::loadSeconds()))
    {
      test::report(measured);
      EXPECT_GT(measured.posted, 0u);
    }
  }
}

// Casino and poker apart, then at once on the same database: how much each slows the other.
TEST_F(LoadTest, CasinoAndPokerTogether)
{
  constexpr std::uint32_t kCasinoThreads = 32;
  constexpr std::uint32_t kPokerThreads  = 16;
  fundPlayers(1, test::kLoadCasinoPlayers);
  seatTables(kPokerThreads);
  for (const Measured& measured : test::runTogether({pokerHands("engine: poker alone", kPokerThreads)}, test::loadSeconds()))
  {
    test::report(measured);
  }

  for (const Measured& measured : test::runTogether({casinoBets("engine: casino alone", kCasinoThreads)}, test::loadSeconds()))
  {
    test::report(measured);
  }

  for (const Measured& measured : test::runTogether(
         {pokerHands("engine: poker + casino: poker", kPokerThreads), casinoBets("engine: poker + casino: casino", kCasinoThreads)}, test::loadSeconds()))
  {
    test::report(measured);
  }
}
