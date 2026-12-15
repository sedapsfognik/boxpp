// Load tests through HTTP: the same operations as LoadTest.cpp, posted to a running ledger_service's
// admin server by its generated C++ client, so the numbers include JSON, the HTTP server, the batch
// handler and the 207 receipts. Each thread is one client, one call at a time, and every client
// shares one boxpp::CurlTransport, as a service would (it keeps its connections alive). Casino
// bets go one to a call and ten to a batch.
// Skipped unless LEDGER_LOAD_TEST=1 and LEDGER_LOAD_HTTP_URL names the admin server
// (support/LoadSettings.hpp). The service's database keeps what earlier runs posted: every key
// carries the run's start time.

#include "BalanceOpenedValidator.hpp"
#include "CasinoBetPlacedValidator.hpp"
#include "PokerBoughtInValidator.hpp"
#include "PokerHandNetsSettledValidator.hpp"
#include "Receipt.hpp"
#include "generated/cpp/client/LedgerServiceAdminClient.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "support/Load.hpp"
#include "support/LoadRequests.hpp"
#include "support/LoadRun.hpp"
#include "support/LoadSettings.hpp"
#include "support/TestValues.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <boxpp/client/ClientResult.hpp>
#include <boxpp/client/CurlTransport.hpp>
#include <curl/curl.h>
#include <gtest/gtest.h>
#include <settings/ClientSettingsValidator.hpp>

using namespace ledger;
using ledger::test::Load;
using ledger::test::LoadStep;
using ledger::test::Measured;
using ledger_api::LedgerServiceAdminClient;

namespace
{

// What a batch call did: each receipt Posted or not; a call that failed fails its whole batch.
LoadStep stepOf(const boxpp::ClientResult<std::vector<Receipt>>& answer, const std::uint64_t batch) noexcept
{
  if (!answer.ok() || !answer.data)
  {
    return {
      .posted  = 0,
      .failed  = batch,
      .failure = "HTTP " + std::to_string(answer.statusCode) + ": " + answer.error.value_or("no receipts"),
    };
  }
  LoadStep step;
  for (const Receipt& receipt : *answer.data)
  {
    if (receipt.result() == PostingResult::Posted)
    {
      ++step.posted;
      continue;
    }
    if (++step.failed == 1)
    {
      step.failure = ledger_api::toStringStd(receipt.result());
    }
  }
  return step;
}

// Whether every receipt of a setup batch says the operation is in the ledger (posted now or before).
bool allInTheLedger(const boxpp::ClientResult<std::vector<Receipt>>& answer, const std::uint64_t batch) noexcept
{
  if (!answer.ok() || !answer.data || answer.data->size() != batch)
  {
    return false;
  }
  for (const Receipt& receipt : *answer.data)
  {
    if (receipt.result() != PostingResult::Posted && receipt.result() != PostingResult::AlreadyPosted)
    {
      return false;
    }
  }
  return true;
}

class HttpLoadTest : public ::testing::Test
{
protected:
  void SetUp() override
  {
    if (!test::loadTestsEnabled())
    {
      GTEST_SKIP() << "LEDGER_LOAD_TEST is not 1";
    }
    if (!test::httpLoadUrl())
    {
      GTEST_SKIP() << "LEDGER_LOAD_HTTP_URL is not set";
    }
    curl_global_init(CURL_GLOBAL_ALL); // before any thread makes a curl handle
    url_       = test::httpLoadUrl().value_or("");
    transport_ = std::make_shared<boxpp::CurlTransport>();
    run_       = std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
  }

  // A client over the test's one transport, built from its settings like a service builds one (SetUp()
  // skipped the test without a URL, the one value they can refuse).
  std::shared_ptr<LedgerServiceAdminClient> client() const noexcept
  {
    const boxpp::CreateResult<ClientSettings> settings = ClientSettingsValidator::create({
      .base_url = url_,
      .api_key  = test::httpLoadApiKey(),
      .timeout  = std::chrono::milliseconds(10000),
    });
    if (!settings.ok() || !settings.model)
    {
      boxpp::fatal("the load test's client settings: " + settings.error.value_or("refused"));
    }
    return std::make_shared<LedgerServiceAdminClient>(transport_, *settings.model);
  }

  // One client per thread.
  std::shared_ptr<std::vector<std::shared_ptr<LedgerServiceAdminClient>>> clients(const std::uint32_t threads) const noexcept
  {
    std::shared_ptr<std::vector<std::shared_ptr<LedgerServiceAdminClient>>> made = std::make_shared<std::vector<std::shared_ptr<LedgerServiceAdminClient>>>();
    for (std::uint32_t thread = 0; thread < threads; ++thread)
    {
      made->push_back(client());
    }
    return made;
  }

  // Funds players first..first+count-1 (once: a later run finds them funded), 100 to a batch, 16
  // threads at a time.
  void fundPlayers(const std::uint64_t first, const std::uint64_t count) noexcept
  {
    constexpr std::uint64_t kBatch = 100;
    std::atomic<std::uint64_t> next{first};
    std::atomic<std::uint64_t> missing{0};
    std::vector<std::thread> threads;
    for (std::uint32_t thread = 0; thread < 16; ++thread)
    {
      threads.emplace_back(
        [this, &next, &missing, first, count]() noexcept
        {
          const std::shared_ptr<LedgerServiceAdminClient> admin = client();
          for (std::uint64_t from = next.fetch_add(kBatch); from < first + count; from = next.fetch_add(kBatch))
          {
            std::vector<BalanceOpened::Fields> batch;
            for (std::uint64_t player = from; player < std::min(from + kBatch, first + count); ++player)
            {
              batch.push_back(test::request<BalanceOpenedValidator>(test::fundJson(player)).fields());
            }
            if (!allInTheLedger(admin->httpAdminPostBalanceOpen(batch), batch.size()))
            {
              missing += batch.size();
            }
          }
        });
    }
    for (std::thread& thread : threads)
    {
      thread.join();
    }
    ASSERT_EQ(missing.load(), 0u) << "players not funded";
  }

  // Seats six funded players at each of `tables` tables (once: a later run finds them seated).
  void seatTables(const std::uint32_t tables) noexcept
  {
    fundPlayers(test::kLoadPokerPlayersFrom, tables * test::kLoadSeats);
    const std::shared_ptr<LedgerServiceAdminClient> admin = client();
    for (std::uint32_t table = 0; table < tables; ++table)
    {
      std::vector<PokerBoughtIn::Fields> batch;
      for (std::uint64_t seat = 0; seat < test::kLoadSeats; ++seat)
      {
        batch.push_back(test::request<PokerBoughtInValidator>(test::buyInJson(table, seat)).fields());
      }
      ASSERT_TRUE(allInTheLedger(admin->httpAdminPostPokerBuyIn(batch), batch.size())) << "table " << table << " not seated";
    }
  }

  // One-cent bets by random casino players at one aggregator, `batch` to a call.
  Load casinoBets(const std::string& name, const std::uint32_t threads, const std::uint64_t batch) noexcept
  {
    const std::shared_ptr<std::vector<std::shared_ptr<LedgerServiceAdminClient>>> perThread = clients(threads);
    return {
      .name    = name,
      .threads = threads,
      .call =
        [this, perThread, batch](const std::uint32_t thread, std::uint64_t) noexcept
      {
        std::vector<CasinoBetPlaced::Fields> bets;
        for (std::uint64_t item = 0; item < batch; ++item)
        {
          const std::uint64_t id     = nextId_++;
          const std::uint64_t player = (id * 2654435761u + thread) % test::kLoadCasinoPlayers + 1;
          bets.push_back(test::request<CasinoBetPlacedValidator>(test::casinoBetJson(player, "agg", run_ + "-" + std::to_string(id))).fields());
        }
        return stepOf(perThread->at(thread)->httpAdminPostCasinoBetPlace(bets), batch);
      },
    };
  }

  // Hands at the thread's own table, one to a call.
  Load pokerHands(const std::string& name, const std::uint32_t threads) noexcept
  {
    const std::shared_ptr<std::vector<std::shared_ptr<LedgerServiceAdminClient>>> perThread = clients(threads);
    return {
      .name    = name,
      .threads = threads,
      .call =
        [this, perThread](const std::uint32_t thread, const std::uint64_t n) noexcept
      {
        const std::string handId = run_ + "-h" + std::to_string(nextId_++);
        const std::vector<PokerHandNetsSettled::Fields> hands{
          test::request<PokerHandNetsSettledValidator>(test::handJson(thread, handId, n % test::kLoadSeats)).fields()};
        return stepOf(perThread->at(thread)->httpAdminPostPokerHandNetsSettle(hands), 1);
      },
    };
  }

  std::string url_;
  std::string run_;
  std::shared_ptr<boxpp::HttpTransport> transport_;
  std::atomic<std::uint64_t> nextId_{1};
};

} // namespace

TEST_F(HttpLoadTest, CasinoBets)
{
  fundPlayers(1, test::kLoadCasinoPlayers);
  for (const std::uint32_t threads : test::threadCounts())
  {
    const std::vector<Load> ways{
      casinoBets("http: casino bets", threads, 1),
      casinoBets("http: casino bets, batch 10", threads, 10),
    };
    for (const Load& way : ways)
    {
      for (const Measured& measured : test::runTogether({way}, test::loadSeconds()))
      {
        test::report(measured);
        EXPECT_GT(measured.posted, 0u);
      }
    }
  }
}

TEST_F(HttpLoadTest, PokerHands)
{
  seatTables(test::mostThreads());
  for (const std::uint32_t threads : test::threadCounts())
  {
    for (const Measured& measured : test::runTogether({pokerHands("http: poker hands", threads)}, test::loadSeconds()))
    {
      test::report(measured);
      EXPECT_GT(measured.posted, 0u);
    }
  }
}
