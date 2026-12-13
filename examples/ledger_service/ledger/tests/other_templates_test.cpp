#include "BalanceAdjustedValidator.hpp"
#include "BalanceOpenedValidator.hpp"
#include "CompensationPaidValidator.hpp"
#include "ManagedToppedUpValidator.hpp"
#include "P2pTransferredValidator.hpp"
#include "PayrollPaidValidator.hpp"
#include "PromoCreditedValidator.hpp"
#include "TournamentBoughtInValidator.hpp"
#include "TournamentCashedOutValidator.hpp"
#include "TournamentClosedValidator.hpp"
#include "TournamentPrizeAwardedValidator.hpp"
#include "TournamentRefundedValidator.hpp"
#include "ledger/templates/other.h"
#include "test_support.h"

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using namespace ledger::templates;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{
// The request models bring the API's global Funds: the engine's is ledger::Funds.
ledger::Funds eur(Amount amount)
{
  return ledger::Funds{
    .unit   = kEur,
    .amount = amount,
  };
}

// T1's close on the wire: the pool in EUR, the chips in tournament chips (money type 4, currency 2001).
constexpr const char* kCloseT1 =
  R"({"tournament_id":"T1","money_config":{"money_type_id":1,"currency_id":978},"chip_config":{"money_type_id":4,"currency_id":2001}})";
} // namespace

TEST(Tournaments, PoolIsHeldForPlayersAndEndsAtZero)
{
  MemoryLedger m;
  for (OwnerId p = 1; p <= 3; ++p)
  {
    m.fund(p, 11);
    const auto buyIn = test::request<TournamentBoughtInValidator>(
      R"({"player_id":)" + std::to_string(p) + R"(,"idempotency_key":"t1-buy-in-)" + std::to_string(p) +
      R"(","tournament_id":"T1","session_id":"T1-table","reason_id":12,"buy_in":{"money_type_id":1,"currency_id":978,"amount":10},)"
      R"("fee":{"money_type_id":1,"currency_id":978,"amount":1},"chips":{"money_type_id":4,"currency_id":2001,"amount":100}})");
    ASSERT_EQ(m.ledger.post(tournament::boughtIn(test::meta(UpdateBalanceReason::BuyIn), buyIn)).result, PostingResult::Posted);
  }
  const AccountKey pool = houseKey(AccountType::TournamentPool, kEur, "T1");
  EXPECT_EQ(m.balance(pool), 30);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseFeeIncome, kEur, "0")), 3);

  // Player 3 is refunded: buy-in and fee back, chips burned.
  const auto refund = test::request<TournamentRefundedValidator>(
    R"({"player_id":3,"idempotency_key":"t1-refund-3","tournament_id":"T1","session_id":"T1-table","reason_id":22,)"
    R"("buy_in":{"money_type_id":1,"currency_id":978,"amount":10},"fee":{"money_type_id":1,"currency_id":978,"amount":1},)"
    R"("chip_config":{"money_type_id":4,"currency_id":2001}})");
  ASSERT_EQ(m.ledger.post(tournament::refunded(test::meta(UpdateBalanceReason::TournamentLogicErrorRestore), refund)).result, PostingResult::Posted);
  EXPECT_EQ(m.available(3), 11);

  // A prize of 15 from the pool of 20 (an overlay is in compat_test); the close takes the rest.
  const auto prize = test::request<TournamentPrizeAwardedValidator>(
    R"({"player_id":1,"tournament_id":"T1","prize_id":"1","funds":{"money_type_id":1,"currency_id":978,"amount":15}})");
  ASSERT_EQ(m.ledger.post(tournament::prizeAwarded(test::meta(UpdateBalanceReason::AwardTournamentPrizes), prize)).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(pool), 5);

  // Closing with chips still in play is refused; after the cashouts the pool's rest goes to the house.
  const auto close = test::request<TournamentClosedValidator>(kCloseT1);
  EXPECT_EQ(m.ledger.post(tournament::closed(test::meta(UpdateBalanceReason::TournamentClosed), close)).result, PostingResult::PreconditionFailed);
  for (OwnerId p = 1; p <= 2; ++p)
  {
    const auto out =
      test::request<TournamentCashedOutValidator>(R"({"player_id":)" + std::to_string(p) + R"(,"idempotency_key":"t1-out-)" + std::to_string(p) +
                                                  R"(","tournament_id":"T1","session_id":"T1-table","money_config":{"money_type_id":4,"currency_id":2001}})");
    ASSERT_EQ(m.ledger.post(tournament::cashedOut(test::meta(UpdateBalanceReason::TournamentCashout), out)).result, PostingResult::Posted);
  }
  ASSERT_EQ(m.ledger.post(tournament::closed(test::meta(UpdateBalanceReason::TournamentClosed), close)).result, PostingResult::Posted);
  EXPECT_EQ(test::statusOf(m.account(pool)), AccountStatus::Closed);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseFeeIncome, kEur, "0")), 2 + 5);
  EXPECT_EQ(m.available(1), 15); // paid 11 to register, won 15
  EXPECT_TRUE(m.reconcile().clean());
}

TEST(Promo, CreditsCompensationPayrollP2PAndManagedFloat)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger
              .post(promo::credited(test::meta(),
                                    test::request<PromoCreditedValidator>(R"({"player_id":1,"idempotency_key":"d1","reason_id":51,"campaign_id":"daily",)"
                                                                          R"("funds":{"money_type_id":1,"currency_id":978,"amount":10}})")))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(compensation::paid(test::meta(),
                                       test::request<CompensationPaidValidator>(
                                         R"({"player_id":1,"idempotency_key":"c1","reason_id":61,"funds":{"money_type_id":1,"currency_id":978,"amount":5}})")))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(payroll::paid(test::meta(),
                                  test::request<PayrollPaidValidator>(
                                    R"({"player_id":1,"idempotency_key":"pay1","reason_id":60,"funds":{"money_type_id":1,"currency_id":978,"amount":20}})")))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(payroll::paid(test::meta(),
                                  test::request<PayrollPaidValidator>(
                                    R"({"player_id":1,"idempotency_key":"pay2","reason_id":60,"funds":{"money_type_id":1,"currency_id":978,"amount":-3}})")))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(managed::toppedUp(
                test::meta(),
                test::request<ManagedToppedUpValidator>(R"({"player_id":1,"idempotency_key":"mf","funds":{"money_type_id":1,"currency_id":978,"amount":8}})")))
              .result,
            PostingResult::Posted);
  EXPECT_EQ(m.available(1), 40);

  // P2P is one entry with one edge between the two players.
  auto out = m.ledger.post(
    p2p::transferred(test::meta(),
                     test::request<P2pTransferredValidator>(
                       R"({"from_player_id":1,"to_player_id":2,"funds":{"money_type_id":1,"currency_id":978,"amount":15},"idempotency_key":"p2p-1"})")));
  ASSERT_EQ(out.result, PostingResult::Posted);
  EXPECT_EQ(out.transfers.size(), 1u);
  EXPECT_EQ(m.available(2), 15);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseBonusExpense, kEur, "daily")), -10);
  EXPECT_EQ(m.balance(houseKey(AccountType::HousePayrollExpense, kEur)), -17);
}

TEST(Ops, ManualAdjustmentNeedsActorAndComment)
{
  MemoryLedger m;
  // The request always names its actor and comment; the entry takes them from the meta, which
  // test::meta() leaves without.
  const auto adjustment = [](const std::string& key, Amount amount) noexcept
  {
    return test::request<BalanceAdjustedValidator>(R"({"player_id":1,"idempotency_key":")" + key +
                                                   R"(","reason_id":2,"funds":{"money_type_id":1,"currency_id":978,"amount":)" + std::to_string(amount) +
                                                   R"(},"actor":"admin:7","comment":"support ticket 42"})");
  };
  EXPECT_EQ(m.ledger.post(balance::adjusted(test::meta(), adjustment("m1", 10))).result, PostingResult::Invalid);
  auto out = m.ledger.post(balance::adjusted(test::staff(), adjustment("m1", 10)));
  ASSERT_EQ(out.result, PostingResult::Posted);
  const auto entry = m.entry(out.entryId);
  ASSERT_TRUE(entry);
  EXPECT_EQ(test::plain(entry->actor()), "admin:7");
  ASSERT_EQ(m.ledger.post(balance::adjusted(test::staff(), adjustment("m2", -4))).result, PostingResult::Posted);
  EXPECT_EQ(m.available(1), 6);
  EXPECT_EQ(m.ledger.post(balance::adjusted(test::staff(), adjustment("m3", -7))).result, PostingResult::InsufficientFunds);
}

TEST(Ops, OpeningBalancesForEveryBucket)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(balance::opened(test::meta(), playerKey(AccountType::PlayerAvailable, 1, kEur), eur(100))).result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(balance::opened(test::meta(), playerKey(AccountType::PlayerInPlay, 1, kEur, "t1"), eur(40))).result, PostingResult::Posted);
  EXPECT_EQ(m.ledger.post(balance::opened(test::meta(), playerKey(AccountType::PlayerAvailable, 1, kEur), eur(100))).result, PostingResult::AlreadyPosted)
    << "one opening balance per account";
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseOpeningBalance, kEur)), -140);

  // The endpoint's form: the player's available balance, with the caller's key.
  const auto request = test::request<BalanceOpenedValidator>(
    R"({"player_id":2,"idempotency_key":"open-2","reason_id":83,"funds":{"money_type_id":1,"currency_id":978,"amount":25}})");
  ASSERT_EQ(m.ledger.post(balance::opened(test::meta(UpdateBalanceReason::PresavedBalance), request)).result, PostingResult::Posted);
  EXPECT_EQ(m.available(2), 25);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseOpeningBalance, kEur)), -165);
}
