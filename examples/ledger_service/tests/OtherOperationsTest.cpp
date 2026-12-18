#include "logic/operations/other/OtherOperations.hpp"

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
#include "logic/core/ProtocolTypes.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"
#include "service/reconcile/IsClean.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/RequestJson.hpp"
#include "support/TestAccess.hpp"
#include "support/TestAccounts.hpp"
#include "support/TestMoney.hpp"
#include "support/TestValues.hpp"

#include <cstdint>
#include <string>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::operations;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

// T1's close on the wire: the pool in EUR, the chips in tournament chips (money type 4, currency 2001).
constexpr const char* kCloseT1 =
  R"({"tournament_id":"T1","money_config":{"money_type_id":1,"currency_id":978},"chip_config":{"money_type_id":4,"currency_id":2001}})";
} // namespace

TEST(Tournaments, PoolIsHeldForPlayersAndEndsAtZero)
{
  MemoryLedger memoryLedger;
  for (std::uint64_t player = 1; player <= 3; ++player)
  {
    memoryLedger.fund(player, 11);

    const TournamentBoughtIn buyIn = test::request<TournamentBoughtInValidator>(
      R"({"player_id":)" + std::to_string(player) + R"(,"idempotency_key":"t1-buy-in-)" + std::to_string(player) +
      R"(","tournament_id":"T1","session_id":"T1-table","reason_id":12,"buy_in":{"money_type_id":1,"currency_id":978,"amount":10},)"
      R"("fee":{"money_type_id":1,"currency_id":978,"amount":1},"chips":{"money_type_id":4,"currency_id":2001,"amount":100}})");

    ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planTournamentBoughtIn(buyIn)).result(), PostingResult::Posted);
  }

  const Account tournamentPoolAccount = getTournamentPoolAccount(test::strong<ExternalRefId>("T1"), kEur);
  EXPECT_EQ(memoryLedger.getBalance(tournamentPoolAccount), 30);
  EXPECT_EQ(memoryLedger.shardsBalance(AccountType::HouseFeeIncome), 3);

  // Player 3 is refunded: buy-in and fee back, chips burned.
  const TournamentRefunded refund = test::request<TournamentRefundedValidator>(
    R"({"player_id":3,"idempotency_key":"t1-refund-3","tournament_id":"T1","session_id":"T1-table","reason_id":22,)"
    R"("buy_in":{"money_type_id":1,"currency_id":978,"amount":10},"fee":{"money_type_id":1,"currency_id":978,"amount":1},)"
    R"("chip_config":{"money_type_id":4,"currency_id":2001}})");

  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planTournamentRefunded(refund)).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(3), 11);

  // A prize of 15 from the pool of 20 (an overlay is in CompatTest.cpp); the close takes the rest.
  const TournamentPrizeAwarded prize = test::request<TournamentPrizeAwardedValidator>(
    R"({"player_id":1,"tournament_id":"T1","prize_id":"1","funds":{"money_type_id":1,"currency_id":978,"amount":15}})");

  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planTournamentPrizeAwarded(prize)).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.getBalance(tournamentPoolAccount), 5);

  // Closing with chips still in play is refused; after the cashouts the pool's rest goes to the house.
  const TournamentClosed close = test::request<TournamentClosedValidator>(kCloseT1);
  EXPECT_EQ(memoryLedger.ledger.post(LedgerService::planTournamentClosed(close)).result(), PostingResult::PreconditionFailed);
  for (std::uint64_t player = 1; player <= 2; ++player)
  {
    const TournamentCashedOut cashOut =
      test::request<TournamentCashedOutValidator>(R"({"player_id":)" + std::to_string(player) + R"(,"idempotency_key":"t1-out-)" + std::to_string(player) +
                                                  R"(","tournament_id":"T1","session_id":"T1-table","money_config":{"money_type_id":4,"currency_id":2001}})");

    ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planTournamentCashedOut(cashOut)).result(), PostingResult::Posted);
  }

  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planTournamentClosed(close)).result(), PostingResult::Posted);
  EXPECT_EQ(test::getStatusOf(memoryLedger.getAccount(tournamentPoolAccount)), AccountStatus::Closed);
  EXPECT_EQ(memoryLedger.shardsBalance(AccountType::HouseFeeIncome), 2 + 5);
  EXPECT_EQ(memoryLedger.available(1), 15); // paid 11 to register, won 15
  EXPECT_TRUE(ledger::isClean(memoryLedger.reconcile()));
}

TEST(Promo, CreditsCompensationPayrollP2PAndManagedFloat)
{
  MemoryLedger memoryLedger;
  ASSERT_EQ(memoryLedger.ledger
              .post(LedgerService::planPromoCredited(
                test::request<PromoCreditedValidator>(R"({"player_id":1,"idempotency_key":"d1","reason_id":51,"campaign_id":"daily",)"
                                                      R"("funds":{"money_type_id":1,"currency_id":978,"amount":10}})")))
              .result(),
            PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger
              .post(LedgerService::planCompensationPaid(test::request<CompensationPaidValidator>(
                R"({"player_id":1,"idempotency_key":"c1","reason_id":61,"funds":{"money_type_id":1,"currency_id":978,"amount":5}})")))
              .result(),
            PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger
              .post(LedgerService::planPayrollPaid(test::request<PayrollPaidValidator>(
                R"({"player_id":1,"idempotency_key":"pay1","reason_id":60,"funds":{"money_type_id":1,"currency_id":978,"amount":20}})")))
              .result(),
            PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger
              .post(LedgerService::planPayrollPaid(test::request<PayrollPaidValidator>(
                R"({"player_id":1,"idempotency_key":"pay2","reason_id":60,"funds":{"money_type_id":1,"currency_id":978,"amount":-3}})")))
              .result(),
            PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger
              .post(LedgerService::planManagedToppedUp(
                test::request<ManagedToppedUpValidator>(R"({"player_id":1,"idempotency_key":"mf","funds":{"money_type_id":1,"currency_id":978,"amount":8}})")))
              .result(),
            PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 40);

  // P2P is one entry with one edge between the two players.
  const PostingOutcome transferred = memoryLedger.ledger.post(LedgerService::planP2pTransferred(test::request<P2pTransferredValidator>(
    R"({"from_player_id":1,"to_player_id":2,"funds":{"money_type_id":1,"currency_id":978,"amount":15},"idempotency_key":"p2p-1"})")));

  ASSERT_EQ(transferred.result(), PostingResult::Posted);
  EXPECT_EQ(transferred.transfers().size(), 1u);
  EXPECT_EQ(memoryLedger.available(2), 15);
  EXPECT_EQ(memoryLedger.getBalance(getHouseBonusExpenseAccount(kEur, test::strong<ExternalRefId>("daily"))), -10);
  EXPECT_EQ(memoryLedger.shardsBalance(AccountType::HousePayrollExpense), -17);
}

TEST(Ops, ManualAdjustmentNeedsActorAndComment)
{
  MemoryLedger memoryLedger;

  // An adjustment's JSON: the request's fields, then who did it and why (`staff`).
  const auto adjustmentJson = [](const std::string& key, const std::int64_t amount, const std::string& staff) noexcept
  {
    return R"({"player_id":1,"idempotency_key":")" + key + R"(","reason_id":2,"funds":)" + test::fundsJson(kEur, amount) + staff + "}";
  };

  const auto adjustment = [&adjustmentJson](const std::string& key, const std::int64_t amount) noexcept
  {
    return test::request<BalanceAdjustedValidator>(adjustmentJson(key, amount, R"(,"actor":"admin:7","comment":"support ticket 42")"));
  };

  // The request names its actor and comment: without either it is refused before any operation.
  EXPECT_TRUE(test::refused<BalanceAdjustedValidator>(adjustmentJson("m1", 10, R"(,"comment":"support ticket 42")"))) << "needs actor";
  EXPECT_TRUE(test::refused<BalanceAdjustedValidator>(adjustmentJson("m1", 10, R"(,"actor":"admin:7")"))) << "needs comment";
  const PostingOutcome adjusted = memoryLedger.ledger.post(LedgerService::planBalanceAdjusted(adjustment("m1", 10)));
  ASSERT_EQ(adjusted.result(), PostingResult::Posted);
  const std::optional<JournalEntryData> journalEntry = memoryLedger.getJournalEntry(adjusted);
  ASSERT_TRUE(journalEntry);
  EXPECT_EQ(test::plainValue(journalEntry->actor()), "admin:7");
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planBalanceAdjusted(adjustment("m2", -4))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 6);
  EXPECT_EQ(memoryLedger.ledger.post(LedgerService::planBalanceAdjusted(adjustment("m3", -7))).result(), PostingResult::InsufficientFunds);
}

TEST(Ops, OpeningBalancesForEveryBucket)
{
  MemoryLedger memoryLedger;

  const auto open = [&memoryLedger](const Account& openedAccount, const std::int64_t amount) noexcept
  {
    return memoryLedger.ledger.post(ledger::operations::balance::opened(openedAccount, test::strong<PositiveCents>(amount), UpdateBalanceReason::Initial))
      .result();
  };

  ASSERT_EQ(open(test::availableAccount(1), 100), PostingResult::Posted);
  ASSERT_EQ(open(getPlayerInPlayAccount(test::strong<PlayerId>(1), kEur, test::strong<ExternalRefId>("t1")), 40), PostingResult::Posted);
  EXPECT_EQ(open(test::availableAccount(1), 100), PostingResult::AlreadyPosted) << "one opening balance per account";
  EXPECT_EQ(memoryLedger.shardsBalance(AccountType::HouseOpeningBalance), -140);

  // The endpoint's form: the player's available balance, with the caller's key.
  const BalanceOpened request = test::request<BalanceOpenedValidator>(
    R"({"player_id":2,"idempotency_key":"open-2","reason_id":83,"funds":{"money_type_id":1,"currency_id":978,"amount":25}})");

  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planBalanceOpened(request)).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(2), 25);
  EXPECT_EQ(memoryLedger.shardsBalance(AccountType::HouseOpeningBalance), -165);
}
