// Transaction handling: a posting is all or nothing, whatever storage call fails; a retried
// posting lands exactly once; and what a posting depends on is checked inside its transaction
// (a rollback can't return a stake twice). See CLAUDE.md, "One posting, one transaction".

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

  StorageResult<std::vector<AccountRow::CPtr>> lockAccounts(const std::vector<AccountId>& ids) noexcept override
  {
    return failing() ? StorageResult<std::vector<AccountRow::CPtr>>::fail(failure()) : inner_->lockAccounts(ids);
  }

  StorageResult<JournalEntryRow::CPtr> findByIdempotencyKey(const std::string& key) noexcept override
  {
    return failing() ? StorageResult<JournalEntryRow::CPtr>::fail(failure()) : inner_->findByIdempotencyKey(key);
  }

  StorageResult<std::optional<JournalEntryId>> findReversalOf(JournalEntryId id) noexcept override
  {
    return failing() ? StorageResult<std::optional<JournalEntryId>>::fail(failure()) : inner_->findReversalOf(id);
  }

  StorageResult<std::vector<JournalEntryId>> entriesWithLink(const Link& link) noexcept override
  {
    return failing() ? StorageResult<std::vector<JournalEntryId>>::fail(failure()) : inner_->entriesWithLink(link);
  }

  StorageResult<JournalEntryId> insertEntry(const NewEntry& entry) noexcept override
  {
    return failing() ? StorageResult<JournalEntryId>::fail(failure()) : inner_->insertEntry(entry);
  }

  StorageStatus insertLinks(JournalEntryId entry, const std::vector<Link>& links) noexcept override
  {
    return failing() ? StorageStatus(failure()) : inner_->insertLinks(entry, links);
  }

  StorageResult<TransferId> insertTransfer(const NewTransfer& transfer) noexcept override
  {
    return failing() ? StorageResult<TransferId>::fail(failure()) : inner_->insertTransfer(transfer);
  }

  StorageStatus insertPostings(const std::vector<PostingRow::CPtr>& postings) noexcept override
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

  StorageResult<StoredEntry::CPtr> loadEntry(JournalEntryId id) noexcept override
  {
    return failing() ? StorageResult<StoredEntry::CPtr>::fail(failure()) : inner_->loadEntry(id);
  }

  StorageResult<AccountRow::CPtr> loadAccount(AccountId id) noexcept override
  {
    return failing() ? StorageResult<AccountRow::CPtr>::fail(failure()) : inner_->loadAccount(id);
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

  StorageResult<AccountRow::CPtr> findAccount(const AccountKey& key) noexcept override
  {
    return inner_->findAccount(key);
  }

  StorageResult<AccountRow::CPtr> account(AccountId id) noexcept override
  {
    return inner_->account(id);
  }

  StorageResult<std::vector<AccountRow::CPtr>> accountsOfOwner(OwnerId owner, const std::vector<AccountType>& types) noexcept override
  {
    return inner_->accountsOfOwner(owner, types);
  }

  StorageResult<StoredEntry::CPtr> entry(JournalEntryId id) noexcept override
  {
    return inner_->entry(id);
  }

  StorageResult<std::vector<JournalEntryId>> entriesByLink(const Link& link) noexcept override
  {
    return inner_->entriesByLink(link);
  }

  StorageResult<std::vector<TransferRow::CPtr>> transfersOf(AccountId account, std::uint64_t limit) noexcept override
  {
    return inner_->transfersOf(account, limit);
  }

  StorageResult<std::optional<JournalEntryId>> latestEntryOf(const std::vector<AccountId>& accounts, JournalTemplate templ) noexcept override
  {
    return inner_->latestEntryOf(accounts, templ);
  }

  StorageResult<std::vector<AccountRow::CPtr>> accountsAfter(AccountId afterId, std::uint64_t limit) noexcept override
  {
    return inner_->accountsAfter(afterId, limit);
  }

  StorageResult<std::vector<PostingRow::CPtr>> postingsOf(AccountId account, Seq afterSeq) noexcept override
  {
    return inner_->postingsOf(account, afterSeq);
  }

  StorageResult<std::vector<StoredEntry::CPtr>> entriesAfter(JournalEntryId afterId, std::uint64_t limit) noexcept override
  {
    return inner_->entriesAfter(afterId, limit);
  }

  StorageResult<std::vector<UnitSum::CPtr>> balanceSumsByUnit() noexcept override
  {
    return inner_->balanceSumsByUnit();
  }

  StorageResult<std::vector<UnitSum::CPtr>> balanceSumsOfType(AccountType type) noexcept override
  {
    return inner_->balanceSumsOfType(type);
  }

  StorageResult<CheckpointRow::CPtr> checkpoint(AccountId account) noexcept override
  {
    return inner_->checkpoint(account);
  }

  StorageStatus saveCheckpoint(const CheckpointRow& checkpoint) noexcept override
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
using Snapshot = std::tuple<std::map<AccountKey, std::tuple<Amount, Seq, bool>>, std::uint64_t>;

Snapshot snapshot(StorageReader& s)
{
  std::map<AccountKey, std::tuple<Amount, Seq, bool>> accounts;
  const auto all = s.accountsAfter(0, 100000);
  EXPECT_TRUE(all.ok());
  for (const auto& a : all.value)
  {
    const auto key = a ? ledger::rows::key(*a) : std::nullopt;
    EXPECT_TRUE(key.has_value()) << "an account row without a key";
    if (a && key)
    {
      accounts.insert_or_assign(*key, std::make_tuple(a->balance().value(), a->seq().value(), a->status() == ledger_api::AccountStatus::Open));
    }
  }
  const auto entries = s.entriesAfter(0, 100000);
  EXPECT_TRUE(entries.ok());
  return {accounts, entries.value.size()};
}

const OwnerId kCarol = 7;
const OwnerId kDave  = 8;

// A story through every kind of posting, each step a spec built on the ledger as the steps before
// left it. One step: a name and the spec (a template's result).
using Step = std::pair<std::string, std::function<Result<JournalEntrySpec>(const MemoryLedger&)>>;

Result<JournalEntrySpec> ok(JournalEntrySpec s)
{
  return Result<JournalEntrySpec>::of(std::move(s));
}

std::vector<Step> story()
{
  using namespace templates::casino;
  const auto meta = test::meta();
  return {
    {"deposit",
     [=](const MemoryLedger&)
     {
       return deposit::approved(meta,
                                {
                                  .player = kCarol,
                                  .funds =
                                    Funds{
                                      .unit   = kEur,
                                      .amount = 10000,
                                    },
                                  .provider        = "Skrill",
                                  .transactionUuid = "dep-1",
                                });
     }},
    {"deposit Dave",
     [=](const MemoryLedger&)
     {
       return deposit::approved(meta,
                                {
                                  .player = kDave,
                                  .funds =
                                    Funds{
                                      .unit   = kEur,
                                      .amount = 10000,
                                    },
                                  .provider        = "Skrill",
                                  .transactionUuid = "dep-2",
                                });
     }},
    {"waitlist",
     [=](const MemoryLedger&)
     {
       return ok(poker::waitlistReserved(meta,
                                         kCarol,
                                         "e1",
                                         Funds{
                                           .unit   = kEur,
                                           .amount = 5000,
                                         },
                                         "wl1"));
     }},
    {"seat",
     [=](const MemoryLedger&)
     {
       return ok(poker::boughtIn(meta,
                                 {
                                   .player = kCarol,
                                   .funds =
                                     Funds{
                                       .unit   = kEur,
                                       .amount = 4000,
                                     },
                                   .entryId        = "e1",
                                   .tableId        = "t1",
                                   .idempotencyKey = "seat1",
                                 }));
     }},
    {"buy-in Dave",
     [=](const MemoryLedger&)
     {
       return ok(poker::boughtIn(meta,
                                 kDave,
                                 "t1",
                                 Funds{
                                   .unit   = kEur,
                                   .amount = 4000,
                                 },
                                 "bi2"));
     }},
    {"hand",
     [=](const MemoryLedger&)
     {
       return poker::handNetsSettled(meta,
                                     {
                                       .tableId = "t1",
                                       .handId  = "h1",
                                       .rake =
                                         Funds{
                                           .unit   = kEur,
                                           .amount = 50,
                                         },
                                       .players =
                                         {
                                           {
                                             .player = kCarol,
                                             .net =
                                               Funds{
                                                 .unit   = kEur,
                                                 .amount = 1450,
                                               },
                                             .participation = 1,
                                           },
                                           {
                                             .player = kDave,
                                             .net =
                                               Funds{
                                                 .unit   = kEur,
                                                 .amount = -1500,
                                               },
                                             .participation = 1,
                                           },
                                         },
                                     });
     }},
    {"cashout",
     [=](const MemoryLedger&)
     {
       return ok(poker::cashedOut(meta, kCarol, kEur, "t1", "co1"));
     }},
    {"bet",
     [=](const MemoryLedger&)
     {
       return casino::betPlaced(meta,
                                {
                                  .player         = kDave,
                                  .aggregator     = "agg",
                                  .roundId        = "r1",
                                  .aggregatorTxId = "b1",
                                  .stake =
                                    Funds{
                                      .unit   = kEur,
                                      .amount = 300,
                                    },
                                });
     }},
    {"rollback",
     [=](const MemoryLedger& m)
     {
       const auto entries = m.entriesByLink(Link{
         .type = LinkType::AggregatorTx,
         .ref  = "b1",
       });
       return ok(casino::rolledBack(meta,
                                    {
                                      .player         = kDave,
                                      .unit           = kEur,
                                      .aggregator     = "agg",
                                      .roundId        = "r1",
                                      .aggregatorTxId = "rb1",
                                      .targetTxIds    = {"b1"},
                                      .targetEntries  = {test::idOf(test::itemAt(entries, 0))},
                                      .legs           = {{
                                                  .account  = AccountType::PlayerAvailable,
                                                  .toPlayer = -300,
                                      }},
                                    }));
     }},
    {"reserve",
     [=](const MemoryLedger&)
     {
       return ok(casino::depositReserved(meta,
                                         kDave,
                                         "dep-2",
                                         Funds{
                                           .unit   = kEur,
                                           .amount = 2000,
                                         }));
     }},
    {"activate",
     [=](const MemoryLedger&)
     {
       return casino::bonusActivated(meta,
                                     {
                                       .owner =
                                         {
                                           .player  = kDave,
                                           .unit    = kEur,
                                           .bonusId = "bonus-1",
                                         },
                                       .depositUuid = "dep-2",
                                       .cashoutCap =
                                         Funds{
                                           .unit   = kEur,
                                           .amount = 10000,
                                         },
                                     });
     }},
    {"settle",
     [=](const MemoryLedger&)
     {
       return casino::bonusSettled(meta,
                                   {
                                     .owner =
                                       {
                                         .player  = kDave,
                                         .unit    = kEur,
                                         .bonusId = "bonus-1",
                                       },
                                     .campaign   = "welcome",
                                     .externalId = "bonus-1",
                                     .bonusBalance =
                                       Funds{
                                         .unit   = kEur,
                                         .amount = 500,
                                       },
                                   });
     }},
    {"withdraw",
     [=](const MemoryLedger&)
     {
       return withdrawal::requested(meta,
                                    {
                                      .player = kCarol,
                                      .funds =
                                        Funds{
                                          .unit   = kEur,
                                          .amount = 1000,
                                        },
                                      .provider        = "Skrill",
                                      .transactionUuid = "wd-1",
                                    });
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
  return m.ledger.post(casino::betPlaced(test::meta(UpdateBalanceReason::CasinoBet),
                                         {
                                           .player         = kDave,
                                           .aggregator     = "agg",
                                           .roundId        = "r-" + tx,
                                           .aggregatorTxId = tx,
                                           .stake =
                                             Funds{
                                               .unit   = kEur,
                                               .amount = 300,
                                             },
                                         }));
}

PostOutcome rollBack(MemoryLedger& m, const std::string& tx, const std::string& target)
{
  const auto entries = m.entriesByLink(Link{
    .type = LinkType::AggregatorTx,
    .ref  = target,
  });
  return m.ledger.post(casino::rolledBack(test::meta(UpdateBalanceReason::CasinoRollback),
                                          {
                                            .player         = kDave,
                                            .unit           = kEur,
                                            .aggregator     = "agg",
                                            .roundId        = "r-" + target,
                                            .aggregatorTxId = tx,
                                            .targetTxIds    = {target},
                                            .targetEntries  = {test::idOf(test::itemAt(entries, 0))},
                                            .legs           = {{
                                                        .account  = AccountType::PlayerAvailable,
                                                        .toPlayer = -300,
                                            }},
                                          }));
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
