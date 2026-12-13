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
#include "TestSupport.hpp"
#include "WithdrawalRequestedValidator.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::templates;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

// A transaction whose `failAt`-th storage call (counted across the whole posting) fails with
// `fault` instead of reaching the in-memory storage.
class FaultyTx final : public StorageTx
{
public:
  FaultyTx(std::unique_ptr<StorageTx> inner, std::uint32_t& calls, const std::uint32_t failAt, const StorageFault fault) noexcept
    : inner_(std::move(inner))
    , calls_(calls)
    , failAt_(failAt)
    , fault_(fault)
  {
  }

  StorageResult<AccountId> resolveAccount(const Account& account) noexcept override
  {
    return failing() ? StorageResult<AccountId>::fail(failure()) : inner_->resolveAccount(account);
  }

  StorageResult<std::vector<AccountData>> lockAccounts(const std::vector<AccountId>& sortedIds) noexcept override
  {
    return failing() ? StorageResult<std::vector<AccountData>>::fail(failure()) : inner_->lockAccounts(sortedIds);
  }

  StorageResult<std::optional<JournalEntryHeaderData>> findByIdempotencyKey(const IdempotencyKey& key) noexcept override
  {
    return failing() ? StorageResult<std::optional<JournalEntryHeaderData>>::fail(failure()) : inner_->findByIdempotencyKey(key);
  }

  StorageResult<std::optional<JournalEntryId>> findReversalOf(const JournalEntryId& id) noexcept override
  {
    return failing() ? StorageResult<std::optional<JournalEntryId>>::fail(failure()) : inner_->findReversalOf(id);
  }

  StorageResult<std::vector<JournalEntryId>> journalEntriesWithLink(const JournalEntryLink& link) noexcept override
  {
    return failing() ? StorageResult<std::vector<JournalEntryId>>::fail(failure()) : inner_->journalEntriesWithLink(link);
  }

  StorageResult<JournalEntryId> insertJournalEntry(const NewJournalEntryData& journalEntry) noexcept override
  {
    return failing() ? StorageResult<JournalEntryId>::fail(failure()) : inner_->insertJournalEntry(journalEntry);
  }

  StorageStatus insertLinks(const JournalEntryId& journalEntry, const std::vector<JournalEntryLink>& links) noexcept override
  {
    return failing() ? StorageStatus(failure()) : inner_->insertLinks(journalEntry, links);
  }

  StorageResult<TransferId> insertTransfer(const NewTransferData& transfer) noexcept override
  {
    return failing() ? StorageResult<TransferId>::fail(failure()) : inner_->insertTransfer(transfer);
  }

  StorageStatus insertPostings(const std::vector<PostingData>& postings) noexcept override
  {
    return failing() ? StorageStatus(failure()) : inner_->insertPostings(postings);
  }

  StorageResult<bool> updateAccount(const AccountData& updated, const Seq& expectedSeq) noexcept override
  {
    return failing() ? StorageResult<bool>::fail(failure()) : inner_->updateAccount(updated, expectedSeq);
  }

  StorageStatus closeAccount(const AccountId& id) noexcept override
  {
    return failing() ? StorageStatus(failure()) : inner_->closeAccount(id);
  }

  StorageResult<std::optional<JournalEntryData>> loadJournalEntry(const JournalEntryId& id) noexcept override
  {
    return failing() ? StorageResult<std::optional<JournalEntryData>>::fail(failure()) : inner_->loadJournalEntry(id);
  }

  StorageResult<std::optional<AccountData>> loadAccount(const AccountId& id) noexcept override
  {
    return failing() ? StorageResult<std::optional<AccountData>>::fail(failure()) : inner_->loadAccount(id);
  }

  // A failed commit leaves nothing behind: the in-memory transaction rolls back when dropped.
  StorageStatus commit() noexcept override
  {
    return failing() ? StorageStatus(failure()) : inner_->commit();
  }

  StorageStatus rollback() noexcept override
  {
    return inner_->rollback();
  }

private:
  bool failing() noexcept
  {
    return ++calls_ == failAt_;
  }

  StorageFailure failure() const noexcept
  {
    return storageFailure(fault_, "injected at storage call " + std::to_string(failAt_));
  }

  std::unique_ptr<StorageTx> inner_;
  std::uint32_t& calls_;
  std::uint32_t failAt_;
  StorageFault fault_;
};

// MemoryStorage whose next transaction fails at one storage call (0: none).
class FaultyStorage final : public Storage
{
public:
  explicit FaultyStorage(std::shared_ptr<MemoryStorage> inner) noexcept : inner_(std::move(inner))
  {
  }

  // The next transaction fails at call `failAt` with `fault`; the ones after it don't.
  void failNextAt(const std::uint32_t failAt, const StorageFault fault) noexcept
  {
    failAt_ = failAt;
    fault_  = fault;
  }

  // Storage calls the last transaction made.
  std::uint32_t calls() const noexcept
  {
    return calls_;
  }

  StorageResult<std::unique_ptr<StorageTx>> begin() noexcept override
  {
    auto tx = inner_->begin();
    if (!tx.ok())
    {
      return tx;
    }
    calls_            = 0;
    const auto failAt = failAt_;
    failAt_           = 0;
    return StorageResult<std::unique_ptr<StorageTx>>::of(std::make_unique<FaultyTx>(std::move(*tx.value), calls_, failAt, fault_));
  }

  StorageResult<std::optional<AccountData>> findAccount(const Account& account) noexcept override
  {
    return inner_->findAccount(account);
  }

  StorageResult<std::optional<AccountData>> account(const AccountId& id) noexcept override
  {
    return inner_->account(id);
  }

  StorageResult<std::vector<AccountData>> accountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept override
  {
    return inner_->accountsOfOwner(owner, types);
  }

  StorageResult<std::optional<JournalEntryData>> journalEntry(const JournalEntryId& id) noexcept override
  {
    return inner_->journalEntry(id);
  }

  StorageResult<std::vector<JournalEntryId>> journalEntriesByLink(const JournalEntryLink& link) noexcept override
  {
    return inner_->journalEntriesByLink(link);
  }

  StorageResult<std::vector<TransferData>> transfersOf(const AccountId& account, const std::uint64_t limit) noexcept override
  {
    return inner_->transfersOf(account, limit);
  }

  StorageResult<std::optional<JournalEntryId>> latestJournalEntryOf(const std::vector<AccountId>& accounts, const JournalTemplate templ) noexcept override
  {
    return inner_->latestJournalEntryOf(accounts, templ);
  }

  StorageResult<std::vector<AccountData>> accountsAfter(const std::optional<AccountId>& after, const std::uint64_t limit) noexcept override
  {
    return inner_->accountsAfter(after, limit);
  }

  StorageResult<std::vector<PostingData>> postingsOf(const AccountId& account, const std::optional<Seq>& afterSeq) noexcept override
  {
    return inner_->postingsOf(account, afterSeq);
  }

  StorageResult<std::vector<JournalEntryData>> journalEntriesAfter(const std::optional<JournalEntryId>& after, const std::uint64_t limit) noexcept override
  {
    return inner_->journalEntriesAfter(after, limit);
  }

  StorageResult<std::vector<MoneyConfigSumData>> balanceSumsByMoneyConfig() noexcept override
  {
    return inner_->balanceSumsByMoneyConfig();
  }

  StorageResult<std::vector<MoneyConfigSumData>> balanceSumsOfType(const AccountType type) noexcept override
  {
    return inner_->balanceSumsOfType(type);
  }

  StorageResult<std::optional<CheckpointData>> checkpoint(const AccountId& account) noexcept override
  {
    return inner_->checkpoint(account);
  }

  StorageStatus saveCheckpoint(const CheckpointData& checkpoint) noexcept override
  {
    return inner_->saveCheckpoint(checkpoint);
  }

private:
  std::shared_ptr<MemoryStorage> inner_;
  std::uint32_t calls_  = 0;
  std::uint32_t failAt_ = 0;
  StorageFault fault_   = StorageFault::Failed;
};

// Everything the ledger holds, to compare before and after a failed posting: every account's
// balance, seq and status, and the number of journal entries.
using Snapshot = std::tuple<std::map<Account, std::tuple<Amount, std::uint64_t, AccountStatus>>, std::uint64_t>;

Snapshot snapshot(StorageReader& s) noexcept
{
  std::map<Account, std::tuple<Amount, std::uint64_t, AccountStatus>> accounts;
  const auto all = s.accountsAfter(std::nullopt, 100000);
  EXPECT_TRUE(all.ok());
  if (const auto* const rows = valueOf(all))
  {
    for (const auto& a : *rows)
    {
      accounts.insert_or_assign(AccountDataValidator::toAccount(a), std::make_tuple(a.balance().value(), a.seq().value(), a.status_id()));
    }
  }
  const auto entries = s.journalEntriesAfter(std::nullopt, 100000);
  EXPECT_TRUE(entries.ok());
  const auto* const journal = valueOf(entries);
  return {accounts, journal ? journal->size() : 0};
}

const std::uint64_t kCarol = 7;
const std::uint64_t kDave  = 8;

// The payments' transaction uuids: Carol's and Dave's deposits (Dave's also qualifies for his
// bonus), Carol's withdrawal.
const std::string kDep1 = test::uuid(1);
const std::string kDep2 = test::uuid(2);
const std::string kWd1  = test::uuid(11);

// A story through every kind of posting, each step a spec built on the ledger as the steps before
// left it. One step: a name and the spec (a template's result).
using Step = std::pair<std::string, std::function<Result<JournalEntrySpec>(const MemoryLedger&)>>;

// A request of type V from its JSON.
template<class V>
test::ModelOf<V> req(const std::string& json) noexcept
{
  return test::request<V>(json);
}

// EUR money in a request: Funds of `amount`, and the MoneyConfig.
std::string eur(const Amount amount) noexcept
{
  return test::fundsJson(kEur, amount);
}

const std::string kEurConfig = test::moneyJson(kEur);

// Player `player`'s JSON fields, as a request starts: `{"player_id":n`.
std::string playerJson(const std::uint64_t player) noexcept
{
  return R"({"player_id":)" + std::to_string(player);
}

// Dave's casino round: callback `tx` of round `roundId` at aggregator "agg".
std::string daveRound(const std::string& roundId, const std::string& tx, const UpdateBalanceReason why) noexcept
{
  return playerJson(kDave) + R"(,"aggregator_id":"agg","round_id":")" + roundId + R"(","aggregator_tx_id":")" + tx + R"(","reason_id":)" +
         std::to_string(ledger_api::toInt(why));
}

// The rollback of Dave's 300 stake `target` by callback `tx` of round `roundId`: its leg and its
// journal entry, as the handler looks them up.
Result<JournalEntrySpec> rollbackOf(const MemoryLedger& m, const std::string& roundId, const std::string& tx, const std::string& target) noexcept
{
  const auto entries      = m.journalEntriesByLink(aggregatorTxLink(test::strong<RefId>(target)));
  const auto* const entry = test::modelAt(entries, 0);
  return casino::rolledBack(req<CasinoRolledBackValidator>(daveRound(roundId, tx, UpdateBalanceReason::CasinoRollback) + R"(,"money_config":)" + kEurConfig +
                                                           R"(,"target_tx_ids":[")" + target + R"("]})"),
                            {test::make<RolledBackValidator>({
                              .type_id   = AccountType::PlayerAvailable,
                              .to_player = test::strong<NonZeroCents>(-300),
                            })},
                            entry ? std::vector<JournalEntryId>{entry->id()} : std::vector<JournalEntryId>{});
}

std::vector<Step> story() noexcept
{
  return {
    {"deposit",
     [](const MemoryLedger&) noexcept
     {
       return deposit::approved(
         req<DepositApprovedValidator>(playerJson(kCarol) + R"(,"funds":)" + eur(10000) + R"(,"provider":1,"transaction_id":")" + kDep1 + R"("})"));
     }},
    {"deposit Dave",
     [](const MemoryLedger&) noexcept
     {
       return deposit::approved(
         req<DepositApprovedValidator>(playerJson(kDave) + R"(,"funds":)" + eur(10000) + R"(,"provider":1,"transaction_id":")" + kDep2 + R"("})"));
     }},
    {"waitlist",
     [](const MemoryLedger&) noexcept
     {
       return poker::waitlistReserved(
         req<PokerWaitlistReservedValidator>(playerJson(kCarol) + R"(,"idempotency_key":"wl1","waitlist_entry_id":"e1","funds":)" + eur(5000) + "}"));
     }},
    {"seat",
     [](const MemoryLedger&) noexcept
     {
       return poker::boughtIn(req<PokerBoughtInValidator>(playerJson(kCarol) + R"(,"idempotency_key":"seat1","reason_id":12,"table_id":"t1","funds":)" +
                                                          eur(4000) + R"(,"waitlist_entry_id":"e1"})"));
     }},
    {"buy-in Dave",
     [](const MemoryLedger&) noexcept
     {
       return poker::boughtIn(
         req<PokerBoughtInValidator>(playerJson(kDave) + R"(,"idempotency_key":"bi2","reason_id":12,"table_id":"t1","funds":)" + eur(4000) + "}"));
     }},
    {"hand",
     [](const MemoryLedger&) noexcept
     {
       return poker::handNetsSettled(req<PokerHandNetsSettledValidator>(R"({"idempotency_key":"hand:t1:h1","table_id":"t1","hand_id":"h1","rake":)" + eur(50) +
                                                                        R"(,"players":[)" + playerJson(kCarol) + R"(,"net":)" + eur(1450) +
                                                                        R"(,"participation":1,"left_table":false},)" + playerJson(kDave) + R"(,"net":)" +
                                                                        eur(-1500) + R"(,"participation":1,"left_table":false}],"reason_id":16})"));
     }},
    {"cashout",
     [](const MemoryLedger&) noexcept
     {
       return poker::cashedOut(
         req<PokerCashedOutValidator>(playerJson(kCarol) + R"(,"idempotency_key":"co1","reason_id":15,"table_id":"t1","money_config":)" + kEurConfig + "}"));
     }},
    {"bet",
     [](const MemoryLedger&) noexcept
     {
       return casino::betPlaced(req<CasinoBetPlacedValidator>(daveRound("r1", "b1", UpdateBalanceReason::CasinoBet) + R"(,"stake":)" + eur(300) + "}"));
     }},
    {"rollback",
     [](const MemoryLedger& m) noexcept
     {
       return rollbackOf(m, "r1", "rb1", "b1");
     }},
    {"reserve",
     [](const MemoryLedger&) noexcept
     {
       return casino::depositReserved(
         req<CasinoDepositReservedValidator>(playerJson(kDave) + R"(,"deposit_id":")" + kDep2 + R"(","funds":)" + eur(2000) + "}"));
     }},
    {"activate",
     [](const MemoryLedger&) noexcept
     {
       return casino::bonusActivated(req<CasinoBonusActivatedValidator>(playerJson(kDave) + R"(,"bonus_id":"bonus-1","deposit_id":")" + kDep2 +
                                                                        R"(","money_config":)" + kEurConfig + R"(,"cashout_cap":)" + eur(10000) + "}"));
     }},
    {"settle",
     [](const MemoryLedger&) noexcept
     {
       return casino::bonusSettled(
         req<CasinoBonusSettledValidator>(playerJson(kDave) + R"(,"bonus_id":"bonus-1","campaign_id":"welcome","settlement_id":"bonus-1","bonus_balance":)" +
                                          eur(500) + R"(,"completed":true})"));
     }},
    {"withdraw",
     [](const MemoryLedger&) noexcept
     {
       return withdrawal::requested(
         req<WithdrawalRequestedValidator>(playerJson(kCarol) + R"(,"funds":)" + eur(1000) + R"(,"provider":1,"transaction_id":")" + kWd1 + R"("})"));
     }},
  };
}

} // namespace

// Every step, failing at every storage call it makes (Failed: nothing posted; Retryable: the
// engine retries and posts once): the ledger is exactly as before the failure, reconciliation is
// clean, and posting the step again lands once.
TEST(Transactions, AFailureAnywhereInAPostingLeavesNothingBehind)
{
  for (const StorageFault fault : {StorageFault::Failed, StorageFault::Retryable, StorageFault::Duplicate})
  {
    const auto steps = story();
    for (std::uint64_t step = 0; step < steps.size(); ++step)
    {
      for (std::uint32_t failAt = 1;; ++failAt)
      {
        MemoryLedger m;
        const auto faulty = std::make_shared<FaultyStorage>(m.storage);
        Ledger ledger(m.catalog, faulty, test::options());
        for (std::uint64_t before = 0; before < step; ++before)
        {
          const auto* const earlier = boxpp::elementAt(steps, before);
          ASSERT_TRUE(earlier);
          const auto out = ledger.post(earlier->second(m));
          ASSERT_TRUE(posted(out)) << earlier->first << ": " << test::words(out);
        }
        const auto* const current = boxpp::elementAt(steps, step);
        ASSERT_TRUE(current);
        const Snapshot clean = snapshot(*m.storage);
        faulty->failNextAt(failAt, fault);
        const auto out   = ledger.post(current->second(m));
        const bool fired = failAt <= faulty->calls();
        SCOPED_TRACE(current->first + ", " + ledger_api::toStringStd(fault) + " at storage call " + std::to_string(failAt));
        if (!fired)
        {
          // The posting made fewer calls than failAt: it ran clean, and so did every failure before.
          ASSERT_TRUE(posted(out)) << test::words(out);
          break;
        }
        if (fault == StorageFault::Retryable)
        {
          ASSERT_TRUE(posted(out)) << "a dead transaction is retried: " << test::words(out);
        }
        else
        {
          EXPECT_FALSE(posted(out)) << "the failure is the answer";
          EXPECT_EQ(snapshot(*m.storage), clean) << "a failed posting left something behind";
          const auto again = ledger.post(current->second(m));
          ASSERT_TRUE(posted(again)) << test::words(again);
        }
        // Exactly once: the same request again is AlreadyPosted (or NothingToPost for a step
        // that moves nothing).
        const auto repeat = ledger.post(current->second(m));
        EXPECT_TRUE(repeat.result() == PostingResult::AlreadyPosted || repeat.result() == PostingResult::NothingToPost)
          << ledger_api::toStringStd(repeat.result());
        const auto report = m.reconcile();
        EXPECT_TRUE(ledger::clean(report)) << test::describe(report);
      }
    }
  }
}

namespace
{
PostingOutcome stake(MemoryLedger& m, const std::string& tx) noexcept
{
  return m.ledger.post(
    casino::betPlaced(req<CasinoBetPlacedValidator>(daveRound("r-" + tx, tx, UpdateBalanceReason::CasinoBet) + R"(,"stake":)" + eur(300) + "}")));
}

PostingOutcome rollBack(MemoryLedger& m, const std::string& tx, const std::string& target) noexcept
{
  return m.ledger.post(rollbackOf(m, "r-" + target, tx, target));
}

// Reverses the journal entry a posting wrote, as staff "test".
PostingOutcome reverseEntry(MemoryLedger& m, const PostingOutcome& outcome) noexcept
{
  EXPECT_TRUE(outcome.journal_entry_id().has_value()) << "nothing to reverse";
  return outcome.journal_entry_id() ? m.ledger.reverse(*outcome.journal_entry_id(), UpdateBalanceReason::ManualBalanceEdit, test::strong<Actor>("test"))
                                    : outcome;
}
} // namespace

// The aggregator rolls the same bet back twice (two rollback callbacks): the stake comes back once.
TEST(Transactions, ABetIsRolledBackOnce)
{
  MemoryLedger m;
  m.fund(kDave, 1000);
  ASSERT_EQ(stake(m, "b1").result(), PostingResult::Posted);
  ASSERT_EQ(rollBack(m, "rb1", "b1").result(), PostingResult::Posted);
  EXPECT_EQ(rollBack(m, "rb2", "b1").result(), PostingResult::PreconditionFailed);
  EXPECT_EQ(m.available(kDave), 1000);
  EXPECT_TRUE(ledger::clean(m.reconcile()));
}

// A reversed bet can't be rolled back, and a rolled-back bet can't be reversed: either way the
// stake would come back twice.
TEST(Transactions, RollbackAndReversalExcludeEachOther)
{
  MemoryLedger m;
  m.fund(kDave, 1000);
  const auto b1 = stake(m, "b1");
  ASSERT_EQ(b1.result(), PostingResult::Posted);
  ASSERT_EQ(reverseEntry(m, b1).result(), PostingResult::Posted);
  EXPECT_EQ(rollBack(m, "rb1", "b1").result(), PostingResult::PreconditionFailed);

  const auto b2 = stake(m, "b2");
  ASSERT_EQ(b2.result(), PostingResult::Posted);
  ASSERT_EQ(rollBack(m, "rb2", "b2").result(), PostingResult::Posted);
  EXPECT_EQ(reverseEntry(m, b2).result(), PostingResult::PreconditionFailed);
  EXPECT_EQ(m.available(kDave), 1000);
  EXPECT_TRUE(ledger::clean(m.reconcile()));
}
