#pragma once

// Where a row's raw values become a validated model, and back. The storages keep and read raw
// values (a database row, the in-memory tables) and hand out only models (engine/storage.h); the
// engine builds the rows it writes here too. A value that breaks its model is an error here, a
// Corrupt failure at the storage's edge: nothing unvalidated leaves the storage.

#include "ledger/core/errors.h"
#include "ledger/core/types.h"
#include "ledger/engine/storage.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ledger
{

// --- A row's raw values, as a storage keeps them (never handed out) -----------------------------

struct AccountRecord
{
  AccountId id = 0;
  AccountKey key;
  Amount balance = 0;
  Seq seq        = 0;
  bool open      = true;
};

struct PostingRecord
{
  AccountId accountId    = 0;
  TransferId transferId  = 0;
  JournalEntryId entryId = 0;
  Seq seq                = 0;
  Amount amount          = 0;
  Amount balanceAfter    = 0;
};

struct TransferRecord
{
  TransferId id                       = 0;
  JournalEntryId entryId              = 0;
  AccountId fromId                    = 0;
  AccountId toId                      = 0;
  Amount amount                       = 0;
  std::optional<std::string> groupRef = std::nullopt;
};

struct NewJournalEntry
{
  TemplateRef templ;
  UpdateBalanceReason reason{};
  std::string service;
  std::optional<std::string> idempotencyKey = std::nullopt;
  std::string requestHash;
  std::optional<std::string> metadataJson = std::nullopt;
  std::optional<JournalEntryId> reverses  = std::nullopt;
  std::optional<std::string> actor        = std::nullopt;
  std::optional<std::string> comment      = std::nullopt;
};

struct JournalEntryRecord
{
  JournalEntryId id = 0;
  TemplateRef templ;
  UpdateBalanceReason reason{};
  std::string service;
  std::optional<std::string> idempotencyKey = std::nullopt;
  std::string requestHash;
  std::optional<std::string> metadataJson = std::nullopt;
  std::optional<JournalEntryId> reverses  = std::nullopt;
  std::optional<std::string> actor        = std::nullopt;
  std::optional<std::string> comment      = std::nullopt;
  std::vector<Link> links                 = {};
  std::vector<TransferRecord> transfers   = {};
  std::vector<PostingRecord> postings     = {};
};

namespace rows
{

// --- Raw values → models (an error names the field and why) -------------------------------------

Result<ledger_api::AccountId> accountId(AccountId id) noexcept;
Result<ledger_api::EntryId> entryId(JournalEntryId id) noexcept;
Result<ledger_api::TransferId> transferId(TransferId id) noexcept;

Result<AccountRow::CPtr> account(const AccountRecord& a) noexcept;
Result<NewEntry::CPtr> newEntry(const NewJournalEntry& e) noexcept;
Result<JournalEntryRow::CPtr> journalEntry(JournalEntryId id, const NewJournalEntry& e) noexcept;
Result<StoredEntry::CPtr> storedEntry(const JournalEntryRecord& e) noexcept;
Result<NewTransfer::CPtr> newTransfer(const TransferRecord& t) noexcept; // t.id is ignored
Result<TransferRow::CPtr> transfer(const TransferRecord& t) noexcept;
Result<PostingRow::CPtr> posting(const PostingRecord& p) noexcept;
Result<UnitSum::CPtr> unitSum(const Unit& unit, Amount sum) noexcept;
Result<CheckpointRow::CPtr> checkpoint(AccountId account, Seq seq, Amount balance) noexcept;

// Every element, or the first error.
template<class T, class R, class Fn>
Result<std::vector<T>> all(const std::vector<R>& raw, Fn&& toModel) noexcept
{
  std::vector<T> out;
  out.reserve(raw.size());
  for (const auto& r : raw)
  {
    auto m = toModel(r);
    if (!m.value)
    {
      return Result<std::vector<T>>::fail(std::move(m.error));
    }
    out.push_back(std::move(*m.value));
  }
  return Result<std::vector<T>>::of(std::move(out));
}

// --- Models → raw values (what a storage writes) -------------------------------------------------

NewJournalEntry raw(const NewEntry& e) noexcept;
TransferRecord raw(const NewTransfer& t) noexcept; // id 0: the storage assigns it
PostingRecord raw(const PostingRow& p) noexcept;
Unit unitOf(const MoneyConfig& m) noexcept;
// A stored account's key (what the engine and the templates name it by), or nullopt when the row
// has no money config.
std::optional<AccountKey> key(const AccountRow& row) noexcept;

} // namespace rows

// A model built from a stored row, at a storage's edge: a row that breaks its model is Corrupt.
template<class T>
StorageResult<T> stored(Result<T> built) noexcept
{
  if (!built.value)
  {
    return StorageResult<T>::fail(StorageFault::Corrupt, "a stored row breaks its model: " + built.error);
  }
  return StorageResult<T>::of(std::move(*built.value));
}

} // namespace ledger
