#include "ledger/templates/casino.h"

#include "CasinoBetPlacedValidator.hpp"
#include "CasinoBonusActivatedValidator.hpp"
#include "CasinoDepositReservedValidator.hpp"
#include "CasinoWinPaidValidator.hpp"
#include "test_support.h"

#include <cstdint>
#include <optional>
#include <string>
#include <thread>

#include <gtest/gtest.h>

// The aggregator's callbacks without a bonus, and the bonus wallet's spending order under load. The
// wallet's lifecycle (activation, settlement, rollbacks) is in compat_test.

using namespace ledger;
using namespace ledger::chart;
using namespace ledger::templates::casino;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

const OwnerId player     = 1;
const std::string kBonus = "b-uuid-1";

AccountKey bonusDeposit()
{
  return playerKey(AccountType::PlayerBonusDeposit, player, kEur, kBonus);
}

AccountKey winnings()
{
  return playerKey(AccountType::PlayerBonusWinnings, player, kEur, kBonus);
}

AccountKey clearing()
{
  return houseKey(AccountType::CasinoAggregatorClearing, kEur, "slotegrator");
}

// A deposit's transaction uuid.
const std::string kDeposit = "00000000-0000-4000-8000-000000000001";

// EUR real money (money_type 1, currency 978) as a request's Funds.
std::string eur(Amount amount)
{
  return R"({"money_type_id":1,"currency_id":978,"amount":)" + std::to_string(amount) + "}";
}

// A round's fields (CasinoRound): the player, the aggregator, the round and the callback id `tx`,
// the bonus if any, and the reason.
std::string roundFields(const std::string& tx, const std::optional<std::string>& bonus, std::uint32_t reason)
{
  return R"("player_id":)" + std::to_string(player) + R"(,"aggregator_id":"slotegrator","round_id":"round-)" + tx + R"(","aggregator_tx_id":")" + tx +
         R"(","reason_id":)" + std::to_string(reason) + (bonus ? R"(,"bonus_id":")" + *bonus + R"(")" : std::string());
}

PostOutcome placeBet(MemoryLedger& m, Amount stake, const std::string& tx, std::optional<std::string> bonus = std::nullopt, bool partial = false)
{
  // reason: CasinoBet (74), or CasinoWageringBet (94) for a partial bet
  const auto bet = test::request<CasinoBetPlacedValidator>("{" + roundFields(tx, bonus, partial ? 94 : 74) + R"(,"stake":)" + eur(stake) +
                                                           (partial ? R"(,"partial":true)" : "") + "}");
  return m.ledger.post(betPlaced(test::meta(), bet));
}

PostOutcome payWin(MemoryLedger& m, Amount amount, const std::string& tx, std::optional<std::string> bonus = std::nullopt)
{
  // reason: CasinoWin (75)
  const auto win = test::request<CasinoWinPaidValidator>("{" + roundFields(tx, bonus, 75) + R"(,"funds":)" + eur(amount) + "}");
  return m.ledger.post(winPaid(test::meta(), win));
}

// A live bonus whose principal is `deposit` (reserved from available, then activated).
void activateWithDeposit(MemoryLedger& m, Amount deposit)
{
  const auto reserve = test::request<CasinoDepositReservedValidator>(R"({"player_id":)" + std::to_string(player) + R"(,"deposit_id":")" + kDeposit +
                                                                     R"(","funds":)" + eur(deposit) + "}");
  ASSERT_EQ(m.ledger.post(depositReserved(test::meta(), reserve)).result, PostingResult::Posted);
  const auto activate =
    test::request<CasinoBonusActivatedValidator>(R"({"player_id":)" + std::to_string(player) + R"(,"bonus_id":")" + kBonus + R"(","deposit_id":")" + kDeposit +
                                                 R"(","money_config":{"money_type_id":1,"currency_id":978},"cashout_cap":)" + eur(10 * deposit) + "}");
  const auto out = m.ledger.post(bonusActivated(test::meta(), activate));
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
}

} // namespace

TEST(Casino, BetWithoutBonusDebitsAvailable)
{
  MemoryLedger m;
  m.fund(player, 20);
  ASSERT_EQ(placeBet(m, 15, "tx0").result, PostingResult::Posted);
  EXPECT_EQ(m.available(player), 5);
  EXPECT_EQ(m.balance(clearing()), 15);
  EXPECT_EQ(placeBet(m, 15, "tx1").result, PostingResult::InsufficientFunds);
}

TEST(Casino, PartialBetTakesWhatAvailableHolds)
{
  MemoryLedger m;
  m.fund(player, 20);
  ASSERT_EQ(placeBet(m, 50, "tx0", std::nullopt, true).result, PostingResult::Posted);
  EXPECT_EQ(m.available(player), 0);
  EXPECT_EQ(m.balance(clearing()), 20);
  EXPECT_EQ(placeBet(m, 50, "tx1", std::nullopt, true).result, PostingResult::PreconditionFailed);
}

TEST(Casino, WinWithoutBonusCreditsAvailableAndALostRoundPostsNothing)
{
  MemoryLedger m;
  m.fund(player, 20);
  ASSERT_EQ(placeBet(m, 10, "b1").result, PostingResult::Posted);
  ASSERT_EQ(payWin(m, 25, "w1").result, PostingResult::Posted);
  EXPECT_EQ(m.available(player), 35);
  EXPECT_EQ(m.balance(clearing()), -15);
  EXPECT_EQ(payWin(m, 0, "w2").result, PostingResult::NothingToPost);
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}

TEST(Casino, BonusBetSpendsTheDepositThenAvailableThenHeldWinnings)
{
  MemoryLedger m;
  m.fund(player, 30);
  activateWithDeposit(m, 20); // deposit 20, available 10
  ASSERT_EQ(payWin(m, 15, "w1", kBonus).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(winnings()), 15);

  auto out = placeBet(m, 25, "b1", kBonus);
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  EXPECT_EQ(m.balance(bonusDeposit()), 0);
  EXPECT_EQ(m.available(player), 5);
  EXPECT_EQ(m.balance(winnings()), 15);

  out = placeBet(m, 10, "b2", kBonus);
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  EXPECT_EQ(m.available(player), 0);
  EXPECT_EQ(m.balance(winnings()), 10);
  EXPECT_EQ(placeBet(m, 11, "b3", kBonus).result, PostingResult::InsufficientFunds);
}

TEST(Casino, ResentCallbackPostsOnce)
{
  MemoryLedger m;
  m.fund(player, 100);
  ASSERT_EQ(placeBet(m, 40, "dup").result, PostingResult::Posted);
  EXPECT_EQ(placeBet(m, 40, "dup").result, PostingResult::AlreadyPosted);
  EXPECT_EQ(placeBet(m, 41, "dup").result, PostingResult::IdempotencyConflict);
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
  EXPECT_EQ(m.balance(clearing()), 300);
  EXPECT_EQ(m.balance(bonusDeposit()), 0);
  EXPECT_EQ(m.available(player), 0);
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}
