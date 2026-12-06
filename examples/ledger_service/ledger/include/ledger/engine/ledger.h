#pragma once

#include "ledger/core/catalog.h"
#include "ledger/core/types.h"
#include "ledger/engine/storage.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ledger
{

struct LedgerOptions
{
  int maxRetries = 5; // deadlock / lock-wait retries in post()
};

struct AccountBalance
{
  AccountId id = 0;
  AccountKey key;
  Amount balance = 0;
  bool open      = true;
};

// The posting engine. Generic: it knows ledger accounts, units, transfers and postings, and checks
// every spec against the catalog. Domain knowledge lives in the template modules.
class Ledger
{
public:
  Ledger(std::shared_ptr<const Catalog> catalog, std::shared_ptr<Storage> storage, LedgerOptions options = {});

  // Self-contained: opens, retries and commits its own transaction. Never throws on a storage
  // failure: the outcome is Unavailable (nothing was posted).
  PostOutcome post(const JournalEntrySpec& spec);

  // Joins the caller's open transaction (e.g. account_service writing its own rows and the journal
  // entry atomically). Never commits. Throws RetryableError on deadlock: retry the whole caller
  // transaction. Call it last before commit and do no external I/O afterwards (Appendix B, B7/B8).
  PostOutcome postInTransaction(StorageTx& tx, const JournalEntrySpec& spec);

  // Posts the mirror image of an entry. At most once per entry (idempotent: a repeat returns
  // AlreadyPosted). A reversal can't be reversed.
  PostOutcome
  reverse(JournalEntryId id, ReasonCode reason, const std::string& service, std::optional<std::string> actor = {}, std::optional<std::string> comment = {});
  PostOutcome reverseInTransaction(StorageTx& tx,
                                   JournalEntryId id,
                                   ReasonCode reason,
                                   const std::string& service,
                                   std::optional<std::string> actor   = {},
                                   std::optional<std::string> comment = {});

  // Closes an account whose balance is 0. Idempotent.
  PostResult closeAccount(const AccountKey& key);

  // Reads (committed data).
  Amount balanceOf(const AccountKey& key) const;
  std::optional<AccountBalance> account(const AccountKey& key) const;
  std::vector<AccountBalance> balancesOf(OwnerKindId ownerKind, OwnerId owner, std::optional<Unit> unit = std::nullopt) const;
  std::optional<JournalEntryRecord> entry(JournalEntryId id) const;
  std::vector<JournalEntryRecord> entriesByLink(const Link& link) const;
  // The newest entry of `templ` that posted to any account of `type` the owner has (any unit),
  // e.g. the player's latest withdrawal request.
  std::optional<JournalEntryId> latestEntryOf(OwnerId owner, AccountTypeId type, TemplateId templ) const;

  const Catalog& catalog() const;

private:
  template<class Fn>
  PostOutcome withRetries(Fn&& fn);
  PostOutcome postCore(StorageTx& tx, const JournalEntrySpec& spec, bool reversal, std::optional<JournalEntryId> reverses);
  PostOutcome buildAndPostReversal(
    StorageTx& tx, JournalEntryId id, ReasonCode reason, const std::string& service, std::optional<std::string> actor, std::optional<std::string> comment);

  std::shared_ptr<const Catalog> catalog_;
  std::shared_ptr<Storage> storage_;
  LedgerOptions options_;
};

} // namespace ledger
