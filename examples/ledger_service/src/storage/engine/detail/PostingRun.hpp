#pragma once

#include "Account.hpp"
#include "AccountData.hpp"
#include "LedgerOperationDef.hpp"
#include "NewJournalEntryData.hpp"
#include "PostedEntryData.hpp"
#include "PostedTransfer.hpp"
#include "PostingLegData.hpp"
#include "PostingOutcome.hpp"
#include "TransferLine.hpp"
#include "generated/cpp/boxpp/StorageError.hpp"
#include "logic/core/Catalog.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/core/Result.hpp"
#include "storage/engine/StorageTx.hpp"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <boxpp/service/storage/StorageResult.hpp>

namespace ledger
{

// One posting of a journal entry the catalog already validated, inside an open transaction: the
// posting algorithm of Ledger::post, step by step. Used once: build it, run() it.
class PostingRun
{
public:
  // `reverses`: the journal entry a reversal mirrors (its flows read backwards), absent for a
  // operation's journal entry. Everything is borrowed for the run.
  PostingRun(StorageTx& tx,
             const Catalog& catalog,
             const LedgerOperationDef& getOperationDef,
             const JournalEntrySpec& spec,
             const ServiceName& service,
             const std::optional<JournalEntryId>& reverses) noexcept;

  // The steps below, in order. Never commits: the caller does, or rolls back.
  PostingOutcome run() noexcept;

private:
  // Each step returns the posting's answer when the posting ends there (a refusal, a storage
  // failure, the answer given to the same request before), or nullopt to go on.

  // 1. Resolves (or lazily creates) every declared account and locks them in ascending id order, in
  // one storage call: fills ids_ and lockedStates_.
  std::optional<PostingOutcome> lockDeclaredAccounts() noexcept;
  // 2. Idempotency, checked under the locks with a locking read so a concurrent twin is seen.
  std::optional<PostingOutcome> answerIfPostedBefore() noexcept;
  // 2b. Journal entries acted on (a rollback's targets) and reversals, also under the locks: a
  // target that was reversed or already acted on, or a reversal of a journal entry something acted
  // on, would return the same money twice.
  std::optional<PostingOutcome> checkActedOn() noexcept;
  std::optional<PostingOutcome> checkActedOnTarget(const JournalEntryId& target) noexcept;
  // 3. The planner, if any, decides on the locked balances: its transfers and closes join
  // transfers_ and closeAfter_.
  std::optional<PostingOutcome> runPlanner() noexcept;
  // 3b. Nothing moves. Accounts the journal entry would close are closed if they are empty: no
  // journal entry is written, but the call commits (e.g. a tournament whose pool is already empty).
  PostingOutcome closeEmptyAccounts() noexcept;
  // 4. The effect: every account a transfer moves, from its locked state (accountsAfter_), then the
  // postings with seq and balance_after, per account in transfer order (legs_).
  std::optional<PostingOutcome> collectMovedAccounts() noexcept;
  std::optional<PostingOutcome> computeLegs() noexcept;
  // 4b. No account ends below zero where its type forbids it, and every account to close ends at 0.
  std::optional<PostingOutcome> checkFinalBalances() const noexcept;
  // 5. Writes the journal entry, its links, transfers and postings, the account balances and the
  // closes, in one storage call (one round trip on PostgreSQL), and answers Posted.
  PostingOutcome write() noexcept;
  Result<NewJournalEntryData> getNewJournalEntry() const noexcept;
  // The answer when the journal entry couldn't be written: a concurrent twin's, or the failure's.
  PostingOutcome answerToFailedInsert(const boxpp::StorageError& failure) noexcept;
  // Everything the posting writes, for the storage's one call: the journal entry, its links (the
  // spec's and one per journal entry it acts on), its transfers with their postings, the accounts.
  Result<JournalEntryWriteData> getJournalEntryWrite() const noexcept;
  Result<std::vector<AccountWriteData>> getAccountWrites() const noexcept;
  // postedTransfers_ from the transfers and the ids the storage gave them, in order.
  std::optional<PostingOutcome> recordPostedTransfers(const std::vector<TransferId>& transferIds) noexcept;
  PostingOutcome posted(const JournalEntryId& journalEntryId) const noexcept;

  // The answer to this request if it was posted before (by key, or as the reversal of reverses_),
  // or nullopt: read again, for a write that found a concurrent twin.
  boxpp::StorageResult<std::optional<PostingOutcome>> getPostedBefore() noexcept;
  // The reversal part of it: AlreadyPosted when reverses_ was reversed before.
  boxpp::StorageResult<std::optional<PostingOutcome>> getReversedBefore() noexcept;

  StorageTx& tx_;
  const Catalog& catalog_;
  const LedgerOperationDef& operationDef_;
  const JournalEntrySpec& spec_;
  const ServiceName& service_;
  const std::optional<JournalEntryId> reverses_;
  const std::string requestHash_;

  // Every declared account's id, and its state as locked.
  std::map<Account, AccountId> ids_;
  std::map<Account, AccountData> lockedStates_;
  // With a key: the journal entry already posted under it, read with the locks (step 1).
  std::optional<PostedEntryData> postedUnderKey_;
  // The journal entry's transfers and the accounts it closes: the spec's, then the planner's.
  std::vector<TransferLine> transfers_;
  std::vector<Account> closeAfter_;
  // Every account a transfer moves, as it is after the journal entry.
  std::map<Account, AccountData> accountsAfter_;
  // What each transfer does to its two accounts, before the journal entry and the transfer have
  // ids: the transfer at index i made legs 2 x i (from) and 2 x i + 1 (to).
  std::vector<PostingLegData> legs_;
  std::vector<PostedTransfer> postedTransfers_;
  std::set<AccountId> closed_;
};

} // namespace ledger
