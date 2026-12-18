// Transaction handling: a posting is all or nothing, whatever storage call fails; a retried
// posting lands exactly once; and what a posting depends on is checked inside its transaction
// (a rollback can't return a stake twice). See CLAUDE.md, "One posting, one transaction".

#include "AccountDataValidator.hpp"
#include "CasinoBetPlacedValidator.hpp"
#include "CasinoBonusActivatedValidator.hpp"
#include "CasinoBonusSettledValidator.hpp"
#include "CasinoDepositReservedValidator.hpp"
#include "CasinoRolledBackValidator.hpp"
#include "DepositApprovedValidator.hpp"
#include "PokerBoughtInValidator.hpp"
#include "PokerCashedOutValidator.hpp"
#include "PokerHandNetsSettledValidator.hpp"
#include "PokerWaitlistReservedValidator.hpp"
#include "RolledBackValidator.hpp"
#include "WithdrawalRequestedValidator.hpp"
#include "enums/StorageErrorTypeConversions.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/PostingWentThrough.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/core/Result.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"
#include "service/reconcile/IsClean.hpp"
#include "storage/engine/Ledger.hpp"
#include "storage/engine/StorageReader.hpp"
#include "support/FaultyStorage.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/RequestJson.hpp"
#include "support/TestAccess.hpp"
#include "support/TestMoney.hpp"
#include "support/TestOptions.hpp"
#include "support/TestValues.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::operations;
using ledger::test::FaultyStorage;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

// Everything the ledger holds, to compare before and after a failed posting: every account's
// balance, seq and status, and the number of journal entries.
using Snapshot = std::tuple<std::map<Account, std::tuple<std::int64_t, std::uint64_t, AccountStatus>>, std::uint64_t>;

Snapshot snapshot(StorageReader& storage) noexcept
{
  std::map<Account, std::tuple<std::int64_t, std::uint64_t, AccountStatus>> accounts;
  const boxpp::StorageResult<std::vector<AccountData>> accountsAfter = storage.getAccountsAfter(std::nullopt, 100000);
  EXPECT_TRUE(accountsAfter.ok());
  if (const std::vector<AccountData>* const rows = valueOf(accountsAfter))
  {
    for (const AccountData& account : *rows)
    {
      accounts.insert_or_assign(AccountDataValidator::toAccount(account),
                                std::make_tuple(account.balance().value(), account.seq().value(), account.statusId()));
    }
  }

  const boxpp::StorageResult<std::vector<JournalEntryData>> journalEntriesAfter = storage.getJournalEntriesAfter(std::nullopt, 100000);
  EXPECT_TRUE(journalEntriesAfter.ok());
  const std::vector<JournalEntryData>* const journal = valueOf(journalEntriesAfter);
  return {accounts, journal ? journal->size() : 0};
}

const std::uint64_t kCarol = 7;
const std::uint64_t kDave  = 8;

// The payments' transaction uuids: Carol's and Dave's deposits (Dave's also qualifies for his
// bonus), Carol's withdrawal.
const std::string kCarolDeposit    = test::uuid(1);
const std::string kDaveDeposit     = test::uuid(2);
const std::string kCarolWithdrawal = test::uuid(11);

// A story through every kind of posting, each step a spec built on the ledger as the steps before
// left it. One step: a name and the spec (an operation's result).
using Step = std::pair<std::string, std::function<Result<JournalEntrySpec>(const MemoryLedger&)>>;

// EUR money in a request: Funds of `amount`, and the MoneyConfig.
std::string eur(const std::int64_t amount) noexcept
{
  return test::fundsJson(kEur, amount);
}

const std::string kEurConfig = test::moneyJson(kEur);

// Player `player`'s JSON fields, as a request starts: `{"player_id":n`.
std::string playerJson(const std::uint64_t player) noexcept
{
  return R"({"player_id":)" + std::to_string(player);
}

// Dave's casino round: callback `callbackId` of round `roundId` at aggregator "agg".
std::string daveRound(const std::string& roundId, const std::string& callbackId, const UpdateBalanceReason why) noexcept
{
  return playerJson(kDave) + R"(,"aggregator_id":"agg","round_id":")" + roundId + R"(","aggregator_tx_id":")" + callbackId + R"(","reason_id":)" +
         std::to_string(ledger_api::toInt(why));
}

// The rollback of Dave's 300 stake `target` by callback `callbackId` of round `roundId`: its leg and its
// journal entry, as the handler looks them up.
Result<JournalEntrySpec>
rollbackOf(const MemoryLedger& memoryLedger, const std::string& roundId, const std::string& callbackId, const std::string& target) noexcept
{
  const std::vector<JournalEntryData> journalEntriesByLink = memoryLedger.getJournalEntriesByLink(getAggregatorTxLink(test::strong<ExternalRefId>(target)));
  const JournalEntryData* const entry                      = test::modelAt(journalEntriesByLink, 0);
  return LedgerService::planCasinoRolledBack(test::request<CasinoRolledBackValidator>(daveRound(roundId, callbackId, UpdateBalanceReason::CasinoRollback) +
                                                                                      R"(,"money_config":)" + kEurConfig + R"(,"target_tx_ids":[")" + target +
                                                                                      R"("]})"),
                                             {test::make<RolledBackValidator>({
                                               .typeId   = AccountType::PlayerAvailable,
                                               .toPlayer = test::strong<NonZeroCents>(-300),
                                             })},
                                             entry ? std::vector<JournalEntryId>{entry->id()} : std::vector<JournalEntryId>{});
}

std::vector<Step> story() noexcept
{
  return {
    {"deposit",
     [](const MemoryLedger&) noexcept
     {
       return LedgerService::planDepositApproved(test::request<DepositApprovedValidator>(playerJson(kCarol) + R"(,"funds":)" + eur(10000) +
                                                                                         R"(,"provider":1,"transaction_id":")" + kCarolDeposit + R"("})"));
     }},
    {"deposit Dave",
     [](const MemoryLedger&) noexcept
     {
       return LedgerService::planDepositApproved(test::request<DepositApprovedValidator>(playerJson(kDave) + R"(,"funds":)" + eur(10000) +
                                                                                         R"(,"provider":1,"transaction_id":")" + kDaveDeposit + R"("})"));
     }},
    {"waitlist",
     [](const MemoryLedger&) noexcept
     {
       return LedgerService::planPokerWaitlistReserved(
         test::request<PokerWaitlistReservedValidator>(playerJson(kCarol) + R"(,"idempotency_key":"wl1","waitlist_entry_id":"e1","funds":)" + eur(5000) + "}"));
     }},
    {"seat",
     [](const MemoryLedger&) noexcept
     {
       return LedgerService::planPokerBoughtIn(test::request<PokerBoughtInValidator>(
         playerJson(kCarol) + R"(,"idempotency_key":"seat1","reason_id":12,"table_id":"t1","funds":)" + eur(4000) + R"(,"waitlist_entry_id":"e1"})"));
     }},
    {"buy-in Dave",
     [](const MemoryLedger&) noexcept
     {
       return LedgerService::planPokerBoughtIn(
         test::request<PokerBoughtInValidator>(playerJson(kDave) + R"(,"idempotency_key":"bi2","reason_id":12,"table_id":"t1","funds":)" + eur(4000) + "}"));
     }},
    {"hand",
     [](const MemoryLedger&) noexcept
     {
       return LedgerService::planPokerHandNetsSettled(test::request<PokerHandNetsSettledValidator>(
         R"({"idempotency_key":"hand:t1:h1","table_id":"t1","hand_id":"h1","rake":)" + eur(50) + R"(,"players":[)" + playerJson(kCarol) + R"(,"net":)" +
         eur(1450) + R"(,"participation":1,"left_table":false},)" + playerJson(kDave) + R"(,"net":)" + eur(-1500) +
         R"(,"participation":1,"left_table":false}],"reason_id":16})"));
     }},
    {"cashout",
     [](const MemoryLedger&) noexcept
     {
       return LedgerService::planPokerCashedOut(test::request<PokerCashedOutValidator>(
         playerJson(kCarol) + R"(,"idempotency_key":"co1","reason_id":15,"table_id":"t1","money_config":)" + kEurConfig + "}"));
     }},
    {"bet",
     [](const MemoryLedger&) noexcept
     {
       return LedgerService::planCasinoBetPlaced(
         test::request<CasinoBetPlacedValidator>(daveRound("r1", "b1", UpdateBalanceReason::CasinoBet) + R"(,"stake":)" + eur(300) + "}"));
     }},
    {"rollback",
     [](const MemoryLedger& memoryLedger) noexcept
     {
       return rollbackOf(memoryLedger, "r1", "rb1", "b1");
     }},
    {"reserve",
     [](const MemoryLedger&) noexcept
     {
       return LedgerService::planCasinoDepositReserved(
         test::request<CasinoDepositReservedValidator>(playerJson(kDave) + R"(,"deposit_id":")" + kDaveDeposit + R"(","funds":)" + eur(2000) + "}"));
     }},
    {"activate",
     [](const MemoryLedger&) noexcept
     {
       return LedgerService::planCasinoBonusActivated(
         test::request<CasinoBonusActivatedValidator>(playerJson(kDave) + R"(,"bonus_id":"bonus-1","deposit_id":")" + kDaveDeposit + R"(","money_config":)" +
                                                      kEurConfig + R"(,"cashout_cap":)" + eur(10000) + "}"));
     }},
    {"settle",
     [](const MemoryLedger&) noexcept
     {
       return LedgerService::planCasinoBonusSettled(test::request<CasinoBonusSettledValidator>(
         playerJson(kDave) + R"(,"bonus_id":"bonus-1","campaign_id":"welcome","settlement_id":"bonus-1","bonus_balance":)" + eur(500) +
         R"(,"completed":true})"));
     }},
    {"withdraw",
     [](const MemoryLedger&) noexcept
     {
       return LedgerService::planWithdrawalRequested(test::request<WithdrawalRequestedValidator>(
         playerJson(kCarol) + R"(,"funds":)" + eur(1000) + R"(,"provider":1,"transaction_id":")" + kCarolWithdrawal + R"("})"));
     }},
  };
}

} // namespace

// Every step, failing at every storage call it makes (Unavailable: nothing posted; Retryable: the
// engine retries and posts once): the ledger is exactly as before the failure, reconciliation is
// clean, and posting the step again lands once.
TEST(Transactions, AFailureAnywhereInAPostingLeavesNothingBehind)
{
  for (const boxpp::StorageErrorType type : {boxpp::StorageErrorType::Unavailable, boxpp::StorageErrorType::Retryable, boxpp::StorageErrorType::Duplicate})
  {
    const std::vector<Step> steps = story();
    for (std::uint64_t step = 0; step < steps.size(); ++step)
    {
      for (std::uint32_t failAt = 1;; ++failAt)
      {
        MemoryLedger memoryLedger;
        const auto faulty = std::make_shared<FaultyStorage>(memoryLedger.storage);
        Ledger ledger(memoryLedger.catalog, faulty, test::testOptions());
        for (std::uint64_t before = 0; before < step; ++before)
        {
          const Step* const earlier = boxpp::elementAt(steps, before);
          ASSERT_TRUE(earlier);
          const PostingOutcome earlierOutcome = ledger.post(earlier->second(memoryLedger));
          ASSERT_TRUE(postingWentThrough(earlierOutcome)) << earlier->first << ": " << test::refusalWords(earlierOutcome);
        }

        const Step* const current = boxpp::elementAt(steps, step);
        ASSERT_TRUE(current);
        const Snapshot clean = snapshot(*memoryLedger.storage);
        faulty->failNextAt(failAt, type);
        const PostingOutcome outcome = ledger.post(current->second(memoryLedger));
        const bool fired             = failAt <= faulty->calls();
        SCOPED_TRACE(current->first + ", " + boxpp::toStringStd(type) + " at storage call " + std::to_string(failAt));
        if (!fired)
        {
          // The posting made fewer calls than failAt: it ran clean, and so did every failure before.
          ASSERT_TRUE(postingWentThrough(outcome)) << test::refusalWords(outcome);
          break;
        }

        if (type == boxpp::StorageErrorType::Retryable)
        {
          ASSERT_TRUE(postingWentThrough(outcome)) << "a dead transaction is retried: " << test::refusalWords(outcome);
        }
        else
        {
          EXPECT_FALSE(postingWentThrough(outcome)) << "the failure is the answer";
          EXPECT_EQ(snapshot(*memoryLedger.storage), clean) << "a failed posting left something behind";
          const PostingOutcome again = ledger.post(current->second(memoryLedger));
          ASSERT_TRUE(postingWentThrough(again)) << test::refusalWords(again);
        }

        // Exactly once: the same request again is AlreadyPosted (or NothingToPost for a step
        // that moves nothing).
        const PostingOutcome repeat = ledger.post(current->second(memoryLedger));
        EXPECT_TRUE(repeat.result() == PostingResult::AlreadyPosted || repeat.result() == PostingResult::NothingToPost)
          << ledger_api::toStringStd(repeat.result());
        const ReconcileReport report = memoryLedger.reconcile();
        EXPECT_TRUE(ledger::isClean(report)) << test::findingsText(report);
      }
    }
  }
}

namespace
{
// Dave's bet of 300 by callback `callbackId`, in round "r-<callbackId>".
PostingOutcome stake(MemoryLedger& memoryLedger, const std::string& callbackId) noexcept
{
  return memoryLedger.ledger.post(LedgerService::planCasinoBetPlaced(
    test::request<CasinoBetPlacedValidator>(daveRound("r-" + callbackId, callbackId, UpdateBalanceReason::CasinoBet) + R"(,"stake":)" + eur(300) + "}")));
}

// The rollback of Dave's bet `target` by callback `callbackId`.
PostingOutcome rollBack(MemoryLedger& memoryLedger, const std::string& callbackId, const std::string& target) noexcept
{
  return memoryLedger.ledger.post(rollbackOf(memoryLedger, "r-" + target, callbackId, target));
}

// Reverses the journal entry a posting wrote, as staff "test".
PostingOutcome reverseEntry(MemoryLedger& memoryLedger, const PostingOutcome& outcome) noexcept
{
  EXPECT_TRUE(outcome.journalEntryId().has_value()) << "nothing to reverse";
  return outcome.journalEntryId() ? memoryLedger.ledger.reverse(*outcome.journalEntryId(), UpdateBalanceReason::ManualBalanceEdit, test::strong<Actor>("test"))
                                  : outcome;
}
} // namespace

// The aggregator rolls the same bet back twice (two rollback callbacks): the stake comes back once.
TEST(Transactions, ABetIsRolledBackOnce)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(kDave, 1000);
  ASSERT_EQ(stake(memoryLedger, "b1").result(), PostingResult::Posted);
  ASSERT_EQ(rollBack(memoryLedger, "rb1", "b1").result(), PostingResult::Posted);
  EXPECT_EQ(rollBack(memoryLedger, "rb2", "b1").result(), PostingResult::PreconditionFailed);
  EXPECT_EQ(memoryLedger.available(kDave), 1000);
  EXPECT_TRUE(ledger::isClean(memoryLedger.reconcile()));
}

// A reversed bet can't be rolled back, and a rolled-back bet can't be reversed: either way the
// stake would come back twice.
TEST(Transactions, RollbackAndReversalExcludeEachOther)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(kDave, 1000);
  const PostingOutcome firstBet = stake(memoryLedger, "b1");
  ASSERT_EQ(firstBet.result(), PostingResult::Posted);
  ASSERT_EQ(reverseEntry(memoryLedger, firstBet).result(), PostingResult::Posted);
  EXPECT_EQ(rollBack(memoryLedger, "rb1", "b1").result(), PostingResult::PreconditionFailed);

  const PostingOutcome secondBet = stake(memoryLedger, "b2");
  ASSERT_EQ(secondBet.result(), PostingResult::Posted);
  ASSERT_EQ(rollBack(memoryLedger, "rb2", "b2").result(), PostingResult::Posted);
  EXPECT_EQ(reverseEntry(memoryLedger, secondBet).result(), PostingResult::PreconditionFailed);
  EXPECT_EQ(memoryLedger.available(kDave), 1000);
  EXPECT_TRUE(ledger::isClean(memoryLedger.reconcile()));
}
