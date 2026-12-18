#pragma once

#include "Account.hpp"
#include "AccountData.hpp"
#include "JournalEntryData.hpp"
#include "JournalEntryLink.hpp"
#include "LedgerOptions.hpp"
#include "MoneyConfig.hpp"
#include "PostingOutcome.hpp"
#include "logic/core/Catalog.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/core/Result.hpp"
#include "storage/engine/Storage.hpp"
#include "storage/engine/StorageTx.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <boxpp/service/storage/StorageResult.hpp>

namespace ledger
{

// The posting engine. Generic: it knows ledger accounts, money configs, transfers and postings, and checks
// every journal entry against the catalog. Domain knowledge lives in the operation modules. Nothing
// throws: every posting answers a PostingOutcome (the API's Receipt, plus the transfers it posted
// and the accounts it closed), every read a boxpp::StorageResult (it answers as the storage does). It writes LedgerOptions.service on every
// journal entry it posts; the catalog's per-operation service allow-list checks that name.
class Ledger
{
public:
  // A ledger without a catalog or a storage, or with a catalog that has errors, refuses every
  // posting (Invalid) and every read (Unavailable).
  Ledger(std::shared_ptr<const Catalog> catalog, std::shared_ptr<Storage> storage, LedgerOptions options) noexcept;

  // Self-contained: opens, retries (LedgerOptions.max_retries) and commits its own transaction. A
  // database that fails, or stays busy through every retry, is Unavailable (nothing was posted).
  PostingOutcome post(const JournalEntrySpec& spec) noexcept;
  // An operation's result: its error is Invalid, nothing is posted.
  PostingOutcome post(const Result<JournalEntrySpec>& spec) noexcept;

  // Joins the caller's open transaction (e.g. account_service writing its own rows and the journal
  // entry atomically). Never commits. RetryTransaction on a deadlock: retry the whole caller
  // transaction. Call it last before commit and do no external I/O afterwards (Appendix B, B7/B8).
  PostingOutcome postInTransaction(StorageTx& tx, const JournalEntrySpec& spec) noexcept;

  // Posts the mirror image of a journal entry. At most once per journal entry (idempotent: a repeat
  // returns AlreadyPosted). A reversal can't be reversed, nor a journal entry another one acted on.
  PostingOutcome reverse(const JournalEntryId& id,
                         UpdateBalanceReason reason,
                         const std::optional<Actor>& actor     = std::nullopt,
                         const std::optional<Comment>& comment = std::nullopt) noexcept;
  PostingOutcome reverseInTransaction(StorageTx& tx,
                                      const JournalEntryId& id,
                                      UpdateBalanceReason reason,
                                      const std::optional<Actor>& actor     = std::nullopt,
                                      const std::optional<Comment>& comment = std::nullopt) noexcept;

  // Closes an account whose balance is 0: Posted. Idempotent: an account already closed is
  // AlreadyPosted; one with money, or one that doesn't exist, PreconditionFailed.
  PostingResult closeAccount(const Account& account) noexcept;

  // Reads (committed data).
  boxpp::StorageResult<Cents> getBalanceOf(const Account& account) const noexcept; // 0 for an account not created yet
  boxpp::StorageResult<std::optional<AccountData>> getAccount(const Account& account) const noexcept;
  // Every account the owner has of the owner type's account types, in one money config or all.
  boxpp::StorageResult<std::vector<AccountData>>
  getBalances(OwnerType ownerType, const OwnerId& owner, const std::optional<MoneyConfig>& moneyConfig = std::nullopt) const noexcept;
  boxpp::StorageResult<std::optional<JournalEntryData>> getJournalEntry(const JournalEntryId& id) const noexcept;
  boxpp::StorageResult<std::vector<JournalEntryData>> getJournalEntriesByLink(const JournalEntryLink& link) const noexcept;
  // The newest journal entry of `ledgerOperation` that posted to any account of `type` the owner has
  // (any money config), e.g. the player's latest withdrawal request.
  boxpp::StorageResult<std::optional<JournalEntryId>>
  getLatestJournalEntry(const OwnerId& owner, AccountType type, LedgerOperation ledgerOperation) const noexcept;

  // Whether the ledger can work: a catalog without errors and a storage.
  bool ready() const noexcept;
  const Catalog& getCatalog() const noexcept; // ready() only: without a catalog it stops the process
  const LedgerOptions& getOptions() const noexcept;

private:
  // The self-contained calls (post, reverse, closeAccount): `postOnce` runs in a transaction of its own,
  // retried up to max_retries times while the transaction dies.
  PostingOutcome withRetries(const std::function<PostingOutcome(StorageTx&)>& postOnce) noexcept;
  // Checks the journal entry against the catalog and posts it in `tx` (detail/PostingRun.hpp).
  // `reverses`: the journal entry a reversal mirrors (its reason isn't checked, its flows read
  // backwards), absent for an operation's journal entry.
  PostingOutcome postCore(StorageTx& tx, const JournalEntrySpec& spec, const std::optional<JournalEntryId>& reverses) noexcept;
  // The mirror image of journal entry `id`, read and posted in `tx`.
  PostingOutcome postReversal(
    StorageTx& tx, const JournalEntryId& id, UpdateBalanceReason reason, const std::optional<Actor>& actor, const std::optional<Comment>& comment) noexcept;
  // The storage when the ledger is ready(), else nullptr.
  Storage* getLiveStorage() const noexcept;

  std::shared_ptr<const Catalog> catalog_;
  std::shared_ptr<Storage> storage_;
  LedgerOptions options_;
};

} // namespace ledger
