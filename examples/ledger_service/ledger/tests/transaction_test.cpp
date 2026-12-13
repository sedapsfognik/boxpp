// Transaction handling: a posting is all or nothing, whatever storage call fails; a retried
// posting lands exactly once; and what a posting depends on is checked inside its transaction
// (a rollback can't return a stake twice). See CLAUDE.md, "One posting, one transaction".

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
#include "WithdrawalRequestedValidator.hpp"
#include "test_support.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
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
  FaultyTx(std::unique_ptr<StorageTx> inner, std::uint32_t& calls, std::uint32_t failAt, StorageFault fault)
    : inner_(std::move(inner))
    , calls_(calls)
    , failAt_(failAt)
    , fault_(fault)
  {
  }

  StorageResult<AccountId> resolveAccount(const AccountKey& key) noexcept override
  {
    return failing() ? StorageResult<AccountId>::fail(failure()) : inner_->resolveAccount(key);
  }

  StorageResult<std::vector<AccountData::CPtr>> lockAccounts(const std::vector<AccountId>& ids) noexcept override
  {
    return failing() ? StorageResult<std::vector<AccountData::CPtr>>::fail(failure()) : inner_->lockAccounts(ids);
  }

  StorageResult<JournalEntryHeaderData::CPtr> findByIdempotencyKey(const std::string& key) noexcept override
  {
    return failing() ? StorageResult<JournalEntryHeaderData::CPtr>::fail(failure()) : inner_->findByIdempotencyKey(key);
  }

  StorageResult<std::optional<JournalEntryId>> findReversalOf(JournalEntryId id) noexcept override
  {
    return failing() ? StorageResult<std::optional<JournalEntryId>>::fail(failure()) : inner_->findReversalOf(id);
  }

  StorageResult<std::vector<JournalEntryId>> entriesWithLink(const Link& link) noexcept override
  {
    return failing() ? StorageResult<std::vector<JournalEntryId>>::fail(failure()) : inner_->entriesWithLink(link);
  }

  StorageResult<JournalEntryId> insertEntry(const NewJournalEntryData& entry) noexcept override
  {
    return failing() ? StorageResult<JournalEntryId>::fail(failure()) : inner_->insertEntry(entry);
  }

  StorageStatus insertLinks(JournalEntryId entry, const std::vector<Link>& links) noexcept override
  {
    return failing() ? StorageStatus(failure()) : inner_->insertLinks(entry, links);
  }

  StorageResult<TransferId> insertTransfer(const NewTransferData& transfer) noexcept override
  {
    return failing() ? StorageResult<TransferId>::fail(failure()) : inner_->insertTransfer(transfer);
  }

  StorageStatus insertPostings(const std::vector<PostingData::CPtr>& postings) noexcept override
  {
    return failing() ? StorageStatus(failure()) : inner_->insertPostings(postings);
  }

  StorageResult<bool> updateAccount(AccountId id, Amount balance, Seq newSeq, Seq expectedSeq) noexcept override
  {
    return failing() ? StorageResult<bool>::fail(failure()) : inner_->updateAccount(id, balance, newSeq, expectedSeq);
  }

  StorageStatus closeAccount(AccountId id) noexcept override
  {
    return failing() ? StorageStatus(failure()) : inner_->closeAccount(id);
  }

  StorageResult<JournalEntryData::CPtr> loadEntry(JournalEntryId id) noexcept override
  {
    return failing() ? StorageResult<JournalEntryData::CPtr>::fail(failure()) : inner_->loadEntry(id);
  }

  StorageResult<AccountData::CPtr> loadAccount(AccountId id) noexcept override
  {
    return failing() ? StorageResult<AccountData::CPtr>::fail(failure()) : inner_->loadAccount(id);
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
  bool failing()
  {
    return ++calls_ == failAt_;
  }

  StorageFailure failure() const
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
  explicit FaultyStorage(std::shared_ptr<MemoryStorage> inner) : inner_(std::move(inner))
  {
  }

  // The next transaction fails at call `failAt` with `fault`; the ones after it don't.
  void failNextAt(std::uint32_t failAt, StorageFault fault)
  {
    failAt_ = failAt;
    fault_  = fault;
  }

  // Storage calls the last transaction made.
  std::uint32_t calls() const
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
    return StorageResult<std::unique_ptr<StorageTx>>::of(std::make_unique<FaultyTx>(std::move(tx.value), calls_, failAt, fault_));
  }

  StorageResult<AccountData::CPtr> findAccount(const AccountKey& key) noexcept override
  {
    return inner_->findAccount(key);
  }

  StorageResult<AccountData::CPtr> account(AccountId id) noexcept override
  {
    return inner_->account(id);
  }

  StorageResult<std::vector<AccountData::CPtr>> accountsOfOwner(OwnerId owner, const std::vector<AccountType>& types) noexcept override
  {
    return inner_->accountsOfOwner(owner, types);
  }

  StorageResult<JournalEntryData::CPtr> entry(JournalEntryId id) noexcept override
  {
    return inner_->entry(id);
  }

  StorageResult<std::vector<JournalEntryId>> entriesByLink(const Link& link) noexcept override
  {
    return inner_->entriesByLink(link);
  }

  StorageResult<std::vector<TransferData::CPtr>> transfersOf(AccountId account, std::uint64_t limit) noexcept override
  {
    return inner_->transfersOf(account, limit);
  }

  StorageResult<std::optional<JournalEntryId>> latestEntryOf(const std::vector<AccountId>& accounts, JournalTemplate templ) noexcept override
  {
    return inner_->latestEntryOf(accounts, templ);
  }

  StorageResult<std::vector<AccountData::CPtr>> accountsAfter(AccountId afterId, std::uint64_t limit) noexcept override
  {
    return inner_->accountsAfter(afterId, limit);
  }

  StorageResult<std::vector<PostingData::CPtr>> postingsOf(AccountId account, Seq afterSeq) noexcept override
  {
    return inner_->postingsOf(account, afterSeq);
  }

  StorageResult<std::vector<JournalEntryData::CPtr>> entriesAfter(JournalEntryId afterId, std::uint64_t limit) noexcept override
  {
    return inner_->entriesAfter(afterId, limit);
  }

  StorageResult<std::vector<UnitSumData::CPtr>> balanceSumsByUnit() noexcept override
  {
    return inner_->balanceSumsByUnit();
  }

  StorageResult<std::vector<UnitSumData::CPtr>> balanceSumsOfType(AccountType type) noexcept override
  {
    return inner_->balanceSumsOfType(type);
  }

  StorageResult<CheckpointData::CPtr> checkpoint(AccountId account) noexcept override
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

// Everything the ledger holds, to compare before and after a failed posting.
using Snapshot = std::tuple<std::map<AccountKey, std::tuple<Amount, Seq, AccountStatus>>, std::uint64_t>;

Snapshot snapshot(StorageReader& s)
{
  std::map<AccountKey, std::tuple<Amount, Seq, AccountStatus>> accounts;
  const auto all = s.accountsAfter(0, 100000);
  EXPECT_TRUE(all.ok());
  for (const auto& a : all.value)
  {
    EXPECT_TRUE(a) << "a missing account row";
    if (a)
    {
      accounts.insert_or_assign(ledger::rows::key(*a), std::make_tuple(a->balance().value(), a->seq().value(), a->status_id()));
    }
  }
  const auto entries = s.entriesAfter(0, 100000);
  EXPECT_TRUE(entries.ok());
  return {accounts, entries.value.size()};
}

const OwnerId kCarol = 7;
const OwnerId kDave  = 8;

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
auto req(const std::string& json)
{
  return test::request<V>(json);
}

// EUR money in a request: Funds of `amount`, and the MoneyConfig.
std::string eur(const Amount amount)
{
  return test::fundsJson(kEur, amount);
}

const std::string kEurConfig = test::moneyJson(kEur);

// Dave's casino round: callback `tx` of round `roundId` at aggregator "agg".
std::string daveRound(const std::string& roundId, const std::string& tx, UpdateBalanceReason why)
{
  return R"({"player_id":)" + std::to_string(kDave) + R"(,"aggregator_id":"agg","round_id":")" + roundId + R"(","aggregator_tx_id":")" + tx +
         R"(","reason_id":)" + std::to_string(ledger_api::toInt(why));
}

// The rollback of Dave's 300 stake `target` by callback `tx` of round `roundId`: its leg and its
// entry, as the handler looks them up.
Result<JournalEntrySpec>
rollbackOf(const MemoryLedger& m, const templates::Meta& meta, const std::string& roundId, const std::string& tx, const std::string& target)
{
  const auto entries = m.entriesByLink(Link{
    .type = LinkType::AggregatorTx,
    .ref  = target,
  });
  return casino::rolledBack(meta,
                            req<CasinoRolledBackValidator>(daveRound(roundId, tx, UpdateBalanceReason::CasinoRollback) + R"(,"money_config":)" + kEurConfig +
                                                           R"(,"target_tx_ids":[")" + target + R"("]})"),
                            {{
                              .account  = AccountType::PlayerAvailable,
                              .toPlayer = -300,
                            }},
                            {test::idOf(test::itemAt(entries, 0))});
}

std::vector<Step> story()
{
  const auto meta = test::meta();
  return {
    {"deposit",
     [=](const MemoryLedger&)
     {
       return deposit::approved(meta,
                                req<DepositApprovedValidator>(R"({"player_id":)" + std::to_string(kCarol) + R"(,"funds":)" + eur(10000) +
                                                              R"(,"provider":1,"transaction_id":")" + kDep1 + R"("})"));
     }},
    {"deposit Dave",
     [=](const MemoryLedger&)
     {
       return deposit::approved(meta,
                                req<DepositApprovedValidator>(R"({"player_id":)" + std::to_string(kDave) + R"(,"funds":)" + eur(10000) +
                                                              R"(,"provider":1,"transaction_id":")" + kDep2 + R"("})"));
     }},
    {"waitlist",
     [=](const MemoryLedger&)
     {
       return poker::waitlistReserved(meta,
                                      req<PokerWaitlistReservedValidator>(R"({"player_id":)" + std::to_string(kCarol) +
                                                                          R"(,"idempotency_key":"wl1","waitlist_entry_id":"e1","funds":)" + eur(5000) + "}"));
     }},
    {"seat",
     [=](const MemoryLedger&)
     {
       return poker::boughtIn(meta,
                              req<PokerBoughtInValidator>(R"({"player_id":)" + std::to_string(kCarol) +
                                                          R"(,"idempotency_key":"seat1","reason_id":12,"table_id":"t1","funds":)" + eur(4000) +
                                                          R"(,"waitlist_entry_id":"e1"})"));
     }},
    {"buy-in Dave",
     [=](const MemoryLedger&)
     {
       return poker::boughtIn(meta,
                              req<PokerBoughtInValidator>(R"({"player_id":)" + std::to_string(kDave) +
                                                          R"(,"idempotency_key":"bi2","reason_id":12,"table_id":"t1","funds":)" + eur(4000) + "}"));
     }},
    {"hand",
     [=](const MemoryLedger&)
     {
       return poker::handNetsSettled(
         meta,
         req<PokerHandNetsSettledValidator>(R"({"table_id":"t1","hand_id":"h1","rake":)" + eur(50) + R"(,"players":[{"player_id":)" + std::to_string(kCarol) +
                                            R"(,"net":)" + eur(1450) + R"(,"participation":1,"left_table":false},{"player_id":)" + std::to_string(kDave) +
                                            R"(,"net":)" + eur(-1500) + R"(,"participation":1,"left_table":false}],"reason_id":16})"));
     }},
    {"cashout",
     [=](const MemoryLedger&)
     {
       return poker::cashedOut(meta,
                               req<PokerCashedOutValidator>(R"({"player_id":)" + std::to_string(kCarol) +
                                                            R"(,"idempotency_key":"co1","reason_id":15,"table_id":"t1","money_config":)" + kEurConfig + "}"));
     }},
    {"bet",
     [=](const MemoryLedger&)
     {
       return casino::betPlaced(meta, req<CasinoBetPlacedValidator>(daveRound("r1", "b1", UpdateBalanceReason::CasinoBet) + R"(,"stake":)" + eur(300) + "}"));
     }},
    {"rollback",
     [=](const MemoryLedger& m)
     {
       return rollbackOf(m, meta, "r1", "rb1", "b1");
     }},
    {"reserve",
     [=](const MemoryLedger&)
     {
       return casino::depositReserved(
         meta,
         req<CasinoDepositReservedValidator>(R"({"player_id":)" + std::to_string(kDave) + R"(,"deposit_id":")" + kDep2 + R"(","funds":)" + eur(2000) + "}"));
     }},
    {"activate",
     [=](const MemoryLedger&)
     {
       return casino::bonusActivated(meta,
                                     req<CasinoBonusActivatedValidator>(R"({"player_id":)" + std::to_string(kDave) + R"(,"bonus_id":"bonus-1","deposit_id":")" +
                                                                        kDep2 + R"(","money_config":)" + kEurConfig + R"(,"cashout_cap":)" + eur(10000) + "}"));
     }},
    {"settle",
     [=](const MemoryLedger&)
     {
       return casino::bonusSettled(
         meta,
         req<CasinoBonusSettledValidator>(R"({"player_id":)" + std::to_string(kDave) +
                                          R"(,"bonus_id":"bonus-1","campaign_id":"welcome","settlement_id":"bonus-1","bonus_balance":)" + eur(500) +
                                          R"(,"completed":true})"));
     }},
    {"withdraw",
     [=](const MemoryLedger&)
     {
       return withdrawal::requested(meta,
                                    req<WithdrawalRequestedValidator>(R"({"player_id":)" + std::to_string(kCarol) + R"(,"funds":)" + eur(1000) +
                                                                      R"(,"provider":1,"transaction_id":")" + kWd1 + R"("})"));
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
        Ledger ledger(m.catalog, faulty);
        for (std::uint64_t before = 0; before < step; ++before)
        {
          const auto* const earlier = boxpp::elementAt(steps, before);
          ASSERT_TRUE(earlier);
          const auto out = ledger.post(earlier->second(m));
          ASSERT_TRUE(out.ok()) << earlier->first << ": " << out.message;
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
          ASSERT_TRUE(out.ok()) << out.message;
          break;
        }
        if (fault == StorageFault::Retryable)
        {
          ASSERT_TRUE(out.ok()) << "a dead transaction is retried: " << out.message;
        }
        else
        {
          EXPECT_FALSE(out.ok()) << "the failure is the answer";
          EXPECT_EQ(snapshot(*m.storage), clean) << "a failed posting left something behind";
          const auto again = ledger.post(current->second(m));
          ASSERT_TRUE(again.ok()) << again.message;
        }
        // Exactly once: the same request again is AlreadyPosted (or NothingToPost for a step
        // that moves nothing).
        const auto repeat = ledger.post(current->second(m));
        EXPECT_TRUE(repeat.result == PostingResult::AlreadyPosted || repeat.result == PostingResult::NothingToPost) << ledger_api::toStringStd(repeat.result);
        const auto report = m.reconcile();
        EXPECT_TRUE(report.clean()) << test::describe(report);
      }
    }
  }
}

namespace
{
PostOutcome stake(MemoryLedger& m, const std::string& tx)
{
  return m.ledger.post(
    casino::betPlaced(test::meta(UpdateBalanceReason::CasinoBet),
                      req<CasinoBetPlacedValidator>(daveRound("r-" + tx, tx, UpdateBalanceReason::CasinoBet) + R"(,"stake":)" + eur(300) + "}")));
}

PostOutcome rollBack(MemoryLedger& m, const std::string& tx, const std::string& target)
{
  return m.ledger.post(rollbackOf(m, test::meta(UpdateBalanceReason::CasinoRollback), "r-" + target, tx, target));
}
} // namespace

// The aggregator rolls the same bet back twice (two rollback callbacks): the stake comes back once.
TEST(Transactions, ABetIsRolledBackOnce)
{
  MemoryLedger m;
  m.fund(kDave, 1000);
  ASSERT_EQ(stake(m, "b1").result, PostingResult::Posted);
  ASSERT_EQ(rollBack(m, "rb1", "b1").result, PostingResult::Posted);
  EXPECT_EQ(rollBack(m, "rb2", "b1").result, PostingResult::PreconditionFailed);
  EXPECT_EQ(m.available(kDave), 1000);
  EXPECT_TRUE(m.reconcile().clean());
}

// A reversed bet can't be rolled back, and a rolled-back bet can't be reversed: either way the
// stake would come back twice.
TEST(Transactions, RollbackAndReversalExcludeEachOther)
{
  MemoryLedger m;
  m.fund(kDave, 1000);
  const auto b1 = stake(m, "b1");
  ASSERT_EQ(b1.result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.reverse(b1.entryId, UpdateBalanceReason::ManualBalanceEdit, "test").result, PostingResult::Posted);
  EXPECT_EQ(rollBack(m, "rb1", "b1").result, PostingResult::PreconditionFailed);

  const auto b2 = stake(m, "b2");
  ASSERT_EQ(b2.result, PostingResult::Posted);
  ASSERT_EQ(rollBack(m, "rb2", "b2").result, PostingResult::Posted);
  EXPECT_EQ(m.ledger.reverse(b2.entryId, UpdateBalanceReason::ManualBalanceEdit, "test").result, PostingResult::PreconditionFailed);
  EXPECT_EQ(m.available(kDave), 1000);
  EXPECT_TRUE(m.reconcile().clean());
}
