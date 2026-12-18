#include "CasinoBetPlacedValidator.hpp"
#include "CasinoBonusActivatedValidator.hpp"
#include "CasinoDepositReservedValidator.hpp"
#include "CasinoWinPaidValidator.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "service/LedgerService.hpp"
#include "service/reconcile/IsClean.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/RequestJson.hpp"
#include "support/TestAccounts.hpp"
#include "support/TestMoney.hpp"
#include "support/TestValues.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

// The aggregator's callbacks without a bonus, and the bonus wallet's spending order under load. The
// wallet's lifecycle (activation, settlement, rollbacks) is in CompatTest.cpp.

using namespace ledger;
using namespace ledger::operations::casino;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

constexpr std::uint64_t kPlayer = 1;
const std::string kBonus        = "b-uuid-1";

Account bonusDepositAccount() noexcept
{
  return operations::getPlayerBonusDepositAccount(test::strong<ledger_api::PlayerId>(kPlayer), kEur, test::strong<ledger_api::ExternalRefId>(kBonus));
}

Account winningsAccount() noexcept
{
  return operations::getPlayerBonusWinningsAccount(test::strong<ledger_api::PlayerId>(kPlayer), kEur, test::strong<ledger_api::ExternalRefId>(kBonus));
}

// The aggregator's clearing balance: the sum of its shards.
std::int64_t clearingBalance(const MemoryLedger& memoryLedger) noexcept
{
  std::int64_t sum = 0;
  for (const Account& shardAccount : test::aggregatorClearingAccounts("slotegrator"))
  {
    sum += memoryLedger.getBalance(shardAccount).value();
  }

  return sum;
}

// A deposit's transaction uuid.
const std::string kDeposit = test::uuid(1);

// EUR real money as a request's Funds.
std::string eur(const std::int64_t amount) noexcept
{
  return test::fundsJson(kEur, amount);
}

// A round's fields (CasinoRound): the player, the aggregator, the round and the callback id `callbackId`,
// the bonus if any, and the reason.
std::string roundFields(const std::string& callbackId, const std::optional<std::string>& bonus, const UpdateBalanceReason reason) noexcept
{
  return R"("player_id":)" + std::to_string(kPlayer) + R"(,"aggregator_id":"slotegrator","round_id":"round-)" + callbackId + R"(","aggregator_tx_id":")" +
         callbackId + R"(","reason_id":)" + std::to_string(ledger_api::toInt(reason)) + (bonus ? R"(,"bonus_id":")" + *bonus + R"(")" : std::string());
}

PostingOutcome placeBet(MemoryLedger& memoryLedger,
                        const std::int64_t stake,
                        const std::string& callbackId,
                        const std::optional<std::string>& bonus = std::nullopt,
                        const bool partial                      = false) noexcept
{
  const UpdateBalanceReason reason = partial ? UpdateBalanceReason::CasinoWageringBet : UpdateBalanceReason::CasinoBet;

  const CasinoBetPlaced bet = test::request<CasinoBetPlacedValidator>("{" + roundFields(callbackId, bonus, reason) + R"(,"stake":)" + eur(stake) +
                                                                      (partial ? R"(,"partial":true)" : "") + "}");

  return memoryLedger.ledger.post(LedgerService::planCasinoBetPlaced(bet));
}

PostingOutcome
payWin(MemoryLedger& memoryLedger, const std::int64_t amount, const std::string& callbackId, const std::optional<std::string>& bonus = std::nullopt) noexcept
{
  const CasinoWinPaid win =
    test::request<CasinoWinPaidValidator>("{" + roundFields(callbackId, bonus, UpdateBalanceReason::CasinoWin) + R"(,"funds":)" + eur(amount) + "}");

  return memoryLedger.ledger.post(LedgerService::planCasinoWinPaid(win));
}

// A live bonus whose principal is `deposit` (reserved from available, then activated).
void activateWithDeposit(MemoryLedger& memoryLedger, const std::int64_t deposit) noexcept
{
  const CasinoDepositReserved reserve = test::request<CasinoDepositReservedValidator>(R"({"player_id":)" + std::to_string(kPlayer) + R"(,"deposit_id":")" +
                                                                                      kDeposit + R"(","funds":)" + eur(deposit) + "}");

  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planCasinoDepositReserved(reserve)).result(), PostingResult::Posted);

  const CasinoBonusActivated activate =
    test::request<CasinoBonusActivatedValidator>(R"({"player_id":)" + std::to_string(kPlayer) + R"(,"bonus_id":")" + kBonus + R"(","deposit_id":")" + kDeposit +
                                                 R"(","money_config":)" + test::moneyJson(kEur) + R"(,"cashout_cap":)" + eur(10 * deposit) + "}");

  const PostingOutcome activated = memoryLedger.ledger.post(LedgerService::planCasinoBonusActivated(activate));
  ASSERT_EQ(activated.result(), PostingResult::Posted) << test::refusalWords(activated);
}

} // namespace

TEST(Casino, BetWithoutBonusDebitsAvailable)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(kPlayer, 20);
  ASSERT_EQ(placeBet(memoryLedger, 15, "tx0").result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(kPlayer), 5);
  EXPECT_EQ(clearingBalance(memoryLedger), 15);
  EXPECT_EQ(placeBet(memoryLedger, 15, "tx1").result(), PostingResult::InsufficientFunds);
}

TEST(Casino, PartialBetTakesWhatAvailableHolds)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(kPlayer, 20);
  ASSERT_EQ(placeBet(memoryLedger, 50, "tx0", std::nullopt, true).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(kPlayer), 0);
  EXPECT_EQ(clearingBalance(memoryLedger), 20);
  EXPECT_EQ(placeBet(memoryLedger, 50, "tx1", std::nullopt, true).result(), PostingResult::PreconditionFailed);
}

TEST(Casino, WinWithoutBonusCreditsAvailableAndALostRoundPostsNothing)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(kPlayer, 20);
  ASSERT_EQ(placeBet(memoryLedger, 10, "b1").result(), PostingResult::Posted);
  ASSERT_EQ(payWin(memoryLedger, 25, "w1").result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(kPlayer), 35);
  EXPECT_EQ(clearingBalance(memoryLedger), -15);
  EXPECT_EQ(payWin(memoryLedger, 0, "w2").result(), PostingResult::NothingToPost);
  const ReconcileReport report = memoryLedger.reconcile();
  EXPECT_TRUE(ledger::isClean(report)) << test::findingsText(report);
}

TEST(Casino, BonusBetSpendsTheDepositThenAvailableThenHeldWinnings)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(kPlayer, 30);
  activateWithDeposit(memoryLedger, 20); // deposit 20, available 10
  ASSERT_EQ(payWin(memoryLedger, 15, "w1", kBonus).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.getBalance(winningsAccount()), 15);

  const PostingOutcome first = placeBet(memoryLedger, 25, "b1", kBonus);
  ASSERT_EQ(first.result(), PostingResult::Posted) << test::refusalWords(first);
  EXPECT_EQ(memoryLedger.getBalance(bonusDepositAccount()), 0);
  EXPECT_EQ(memoryLedger.available(kPlayer), 5);
  EXPECT_EQ(memoryLedger.getBalance(winningsAccount()), 15);

  const PostingOutcome second = placeBet(memoryLedger, 10, "b2", kBonus);
  ASSERT_EQ(second.result(), PostingResult::Posted) << test::refusalWords(second);
  EXPECT_EQ(memoryLedger.available(kPlayer), 0);
  EXPECT_EQ(memoryLedger.getBalance(winningsAccount()), 10);
  EXPECT_EQ(placeBet(memoryLedger, 11, "b3", kBonus).result(), PostingResult::InsufficientFunds);
}

TEST(Casino, ResentCallbackPostsOnce)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(kPlayer, 100);
  ASSERT_EQ(placeBet(memoryLedger, 40, "dup").result(), PostingResult::Posted);
  EXPECT_EQ(placeBet(memoryLedger, 40, "dup").result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(placeBet(memoryLedger, 41, "dup").result(), PostingResult::IdempotencyConflict);
  EXPECT_EQ(memoryLedger.available(kPlayer), 60);
}

TEST(Casino, ConcurrentBonusBetsNeverSpendMoreThanThePlayerHas)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(kPlayer, 300);
  activateWithDeposit(memoryLedger, 200); // deposit 200, available 100
  std::vector<std::thread> threads;
  for (std::int32_t t = 0; t < 8; ++t)
  {
    threads.emplace_back(
      [&, t]() noexcept
      {
        for (std::int32_t i = 0; i < 10; ++i)
        {
          placeBet(memoryLedger, 5, "c" + std::to_string(t) + "-" + std::to_string(i), kBonus);
        }
      });
  }

  for (std::thread& thread : threads)
  {
    thread.join();
  }

  // 80 bets of 5 against 300: 60 post, the deposit first, and the money is conserved.
  EXPECT_EQ(clearingBalance(memoryLedger), 300);
  EXPECT_EQ(memoryLedger.getBalance(bonusDepositAccount()), 0);
  EXPECT_EQ(memoryLedger.available(kPlayer), 0);
  const ReconcileReport report = memoryLedger.reconcile();
  EXPECT_TRUE(ledger::isClean(report)) << test::findingsText(report);
}
