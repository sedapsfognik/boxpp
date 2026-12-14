#include "CasinoBetPlacedValidator.hpp"
#include "CasinoBonusActivatedValidator.hpp"
#include "CasinoDepositReservedValidator.hpp"
#include "CasinoWinPaidValidator.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/reconcile/IsClean.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/RequestJson.hpp"
#include "support/TestMoney.hpp"
#include "support/TestValues.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

// The aggregator's callbacks without a bonus, and the bonus wallet's spending order under load. The
// wallet's lifecycle (activation, settlement, rollbacks) is in compat_test.

using namespace ledger;
using namespace ledger::templates::casino;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

constexpr std::uint64_t player = 1;
const std::string kBonus       = "b-uuid-1";

Account bonusDepositAccount() noexcept
{
  return templates::playerBonusDepositAccount(test::strong<ledger_api::PlayerId>(player), kEur, test::strong<ledger_api::RefId>(kBonus));
}

Account winningsAccount() noexcept
{
  return templates::playerBonusWinningsAccount(test::strong<ledger_api::PlayerId>(player), kEur, test::strong<ledger_api::RefId>(kBonus));
}

Account clearingAccount() noexcept
{
  return templates::casinoAggregatorClearingAccount(test::strong<ledger_api::RefId>("slotegrator"), kEur);
}

// A deposit's transaction uuid.
const std::string kDeposit = test::uuid(1);

// EUR real money as a request's Funds.
std::string eur(const Amount amount) noexcept
{
  return test::fundsJson(kEur, amount);
}

// A round's fields (CasinoRound): the player, the aggregator, the round and the callback id `tx`,
// the bonus if any, and the reason.
std::string roundFields(const std::string& tx, const std::optional<std::string>& bonus, const UpdateBalanceReason reason) noexcept
{
  return R"("player_id":)" + std::to_string(player) + R"(,"aggregator_id":"slotegrator","round_id":"round-)" + tx + R"(","aggregator_tx_id":")" + tx +
         R"(","reason_id":)" + std::to_string(ledger_api::toInt(reason)) + (bonus ? R"(,"bonus_id":")" + *bonus + R"(")" : std::string());
}

PostingOutcome placeBet(
  MemoryLedger& m, const Amount stake, const std::string& tx, const std::optional<std::string>& bonus = std::nullopt, const bool partial = false) noexcept
{
  const auto reason = partial ? UpdateBalanceReason::CasinoWageringBet : UpdateBalanceReason::CasinoBet;
  const auto bet =
    test::request<CasinoBetPlacedValidator>("{" + roundFields(tx, bonus, reason) + R"(,"stake":)" + eur(stake) + (partial ? R"(,"partial":true)" : "") + "}");
  return m.ledger.post(betPlaced(bet));
}

PostingOutcome payWin(MemoryLedger& m, const Amount amount, const std::string& tx, const std::optional<std::string>& bonus = std::nullopt) noexcept
{
  const auto win = test::request<CasinoWinPaidValidator>("{" + roundFields(tx, bonus, UpdateBalanceReason::CasinoWin) + R"(,"funds":)" + eur(amount) + "}");
  return m.ledger.post(winPaid(win));
}

// A live bonus whose principal is `deposit` (reserved from available, then activated).
void activateWithDeposit(MemoryLedger& m, const Amount deposit) noexcept
{
  const auto reserve = test::request<CasinoDepositReservedValidator>(R"({"player_id":)" + std::to_string(player) + R"(,"deposit_id":")" + kDeposit +
                                                                     R"(","funds":)" + eur(deposit) + "}");
  ASSERT_EQ(m.ledger.post(depositReserved(reserve)).result(), PostingResult::Posted);
  const auto activate =
    test::request<CasinoBonusActivatedValidator>(R"({"player_id":)" + std::to_string(player) + R"(,"bonus_id":")" + kBonus + R"(","deposit_id":")" + kDeposit +
                                                 R"(","money_config":)" + test::moneyJson(kEur) + R"(,"cashout_cap":)" + eur(10 * deposit) + "}");
  const auto out = m.ledger.post(bonusActivated(activate));
  ASSERT_EQ(out.result(), PostingResult::Posted) << test::words(out);
}

} // namespace

TEST(Casino, BetWithoutBonusDebitsAvailable)
{
  MemoryLedger m;
  m.fund(player, 20);
  ASSERT_EQ(placeBet(m, 15, "tx0").result(), PostingResult::Posted);
  EXPECT_EQ(m.available(player), 5);
  EXPECT_EQ(m.balance(clearingAccount()), 15);
  EXPECT_EQ(placeBet(m, 15, "tx1").result(), PostingResult::InsufficientFunds);
}

TEST(Casino, PartialBetTakesWhatAvailableHolds)
{
  MemoryLedger m;
  m.fund(player, 20);
  ASSERT_EQ(placeBet(m, 50, "tx0", std::nullopt, true).result(), PostingResult::Posted);
  EXPECT_EQ(m.available(player), 0);
  EXPECT_EQ(m.balance(clearingAccount()), 20);
  EXPECT_EQ(placeBet(m, 50, "tx1", std::nullopt, true).result(), PostingResult::PreconditionFailed);
}

TEST(Casino, WinWithoutBonusCreditsAvailableAndALostRoundPostsNothing)
{
  MemoryLedger m;
  m.fund(player, 20);
  ASSERT_EQ(placeBet(m, 10, "b1").result(), PostingResult::Posted);
  ASSERT_EQ(payWin(m, 25, "w1").result(), PostingResult::Posted);
  EXPECT_EQ(m.available(player), 35);
  EXPECT_EQ(m.balance(clearingAccount()), -15);
  EXPECT_EQ(payWin(m, 0, "w2").result(), PostingResult::NothingToPost);
  const auto report = m.reconcile();
  EXPECT_TRUE(ledger::isClean(report)) << test::describe(report);
}

TEST(Casino, BonusBetSpendsTheDepositThenAvailableThenHeldWinnings)
{
  MemoryLedger m;
  m.fund(player, 30);
  activateWithDeposit(m, 20); // deposit 20, available 10
  ASSERT_EQ(payWin(m, 15, "w1", kBonus).result(), PostingResult::Posted);
  EXPECT_EQ(m.balance(winningsAccount()), 15);

  const auto first = placeBet(m, 25, "b1", kBonus);
  ASSERT_EQ(first.result(), PostingResult::Posted) << test::words(first);
  EXPECT_EQ(m.balance(bonusDepositAccount()), 0);
  EXPECT_EQ(m.available(player), 5);
  EXPECT_EQ(m.balance(winningsAccount()), 15);

  const auto second = placeBet(m, 10, "b2", kBonus);
  ASSERT_EQ(second.result(), PostingResult::Posted) << test::words(second);
  EXPECT_EQ(m.available(player), 0);
  EXPECT_EQ(m.balance(winningsAccount()), 10);
  EXPECT_EQ(placeBet(m, 11, "b3", kBonus).result(), PostingResult::InsufficientFunds);
}

TEST(Casino, ResentCallbackPostsOnce)
{
  MemoryLedger m;
  m.fund(player, 100);
  ASSERT_EQ(placeBet(m, 40, "dup").result(), PostingResult::Posted);
  EXPECT_EQ(placeBet(m, 40, "dup").result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(placeBet(m, 41, "dup").result(), PostingResult::IdempotencyConflict);
  EXPECT_EQ(m.available(player), 60);
}

TEST(Casino, ConcurrentBonusBetsNeverSpendMoreThanThePlayerHas)
{
  MemoryLedger m;
  m.fund(player, 300);
  activateWithDeposit(m, 200); // deposit 200, available 100
  std::vector<std::thread> threads;
  for (std::int32_t t = 0; t < 8; ++t)
  {
    threads.emplace_back(
      [&, t]() noexcept
      {
        for (std::int32_t i = 0; i < 10; ++i)
        {
          placeBet(m, 5, "c" + std::to_string(t) + "-" + std::to_string(i), kBonus);
        }
      });
  }
  for (auto& th : threads)
  {
    th.join();
  }
  // 80 bets of 5 against 300: 60 post, the deposit first, and the money is conserved.
  EXPECT_EQ(m.balance(clearingAccount()), 300);
  EXPECT_EQ(m.balance(bonusDepositAccount()), 0);
  EXPECT_EQ(m.available(player), 0);
  const auto report = m.reconcile();
  EXPECT_TRUE(ledger::isClean(report)) << test::describe(report);
}
