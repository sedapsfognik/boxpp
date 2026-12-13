#pragma once

#include "ledger/core/catalog.h"
#include "ledger/core/errors.h"
#include "ledger/core/types.h"
#include "ledger/engine/storage.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ledger
{

struct LedgerOptions
{
  std::uint32_t maxRetries = 5; // deadlock / lock-wait retries in post()
};

struct AccountBalance
{
  AccountId id = 0;
  AccountKey key;
  Amount balance       = 0;
  AccountStatus status = AccountStatus::Open;
};

// The posting engine. Generic: it knows ledger accounts, units, transfers and postings, and checks
// every spec against the catalog. Domain knowledge lives in the template modules. Nothing throws:
// every outcome is a PostOutcome or a ReadResult.
class Ledger
{
public:
  // A ledger without a catalog or a storage, or with a catalog that has errors, refuses every
  // posting (Invalid) and every read (Failed).
  Ledger(std::shared_ptr<const Catalog> catalog, std::shared_ptr<Storage> storage, LedgerOptions options = {}) noexcept;

  // Self-contained: opens, retries and commits its own transaction. A database that fails, or stays
  // busy through every retry, is Unavailable (nothing was posted).
  PostOutcome post(const JournalEntrySpec& spec) noexcept;
  // A template's result: its error is Invalid, nothing is posted.
  PostOutcome post(const Result<JournalEntrySpec>& spec) noexcept;

  // Joins the caller's open transaction (e.g. account_service writing its own rows and the journal
  // entry atomically). Never commits. RetryTransaction on a deadlock: retry the whole caller
  // transaction. Call it last before commit and do no external I/O afterwards (Appendix B, B7/B8).
  PostOutcome postInTransaction(StorageTx& tx, const JournalEntrySpec& spec) noexcept;

  // Posts the mirror image of an entry. At most once per entry (idempotent: a repeat returns
  // AlreadyPosted). A reversal can't be reversed.
  PostOutcome reverse(JournalEntryId id,
                      UpdateBalanceReason reason,
                      const std::string& service,
                      std::optional<std::string> actor   = {},
                      std::optional<std::string> comment = {}) noexcept;
  PostOutcome reverseInTransaction(StorageTx& tx,
                                   JournalEntryId id,
                                   UpdateBalanceReason reason,
                                   const std::string& service,
                                   std::optional<std::string> actor   = {},
                                   std::optional<std::string> comment = {}) noexcept;

  // Closes an account whose balance is 0. Idempotent: an account already closed is AlreadyPosted.
  PostingResult closeAccount(const AccountKey& key) noexcept;

  // Reads (committed data).
  ReadResult<Amount> balanceOf(const AccountKey& key) const noexcept; // 0 for an account not created yet
  ReadResult<std::optional<AccountBalance>> account(const AccountKey& key) const noexcept;
  ReadResult<std::vector<AccountBalance>> balancesOf(OwnerType ownerType, OwnerId owner, std::optional<Unit> unit = std::nullopt) const noexcept;
  ReadResult<JournalEntryData::CPtr> entry(JournalEntryId id) const noexcept; // nullptr: no such entry
  ReadResult<std::vector<JournalEntryData::CPtr>> entriesByLink(const Link& link) const noexcept;
  // The newest entry of `templ` that posted to any account of `type` the owner has (any unit),
  // e.g. the player's latest withdrawal request.
  ReadResult<std::optional<JournalEntryId>> latestEntryOf(OwnerId owner, AccountType type, JournalTemplate templ) const noexcept;

  // Whether the ledger can work: a catalog without errors and a storage.
  bool ready() const noexcept;
  const Catalog& catalog() const noexcept; // ready() only

private:
  template<class Fn>
  PostOutcome withRetries(Fn&& fn) noexcept;
  PostOutcome postCore(StorageTx& tx, const JournalEntrySpec& spec, bool reversal, std::optional<JournalEntryId> reverses) noexcept;
  PostOutcome buildAndPostReversal(StorageTx& tx,
                                   JournalEntryId id,
                                   UpdateBalanceReason reason,
                                   const std::string& service,
                                   std::optional<std::string> actor,
                                   std::optional<std::string> comment) noexcept;

  std::shared_ptr<const Catalog> catalog_;
  std::shared_ptr<Storage> storage_;
  LedgerOptions options_;
};

} // namespace ledger
