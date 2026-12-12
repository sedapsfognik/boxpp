#pragma once

// The storage models (protocol/spec/models/storage), built from the engine's values and read back
// into them. There is no raw row struct: a storage keeps and hands out the generated models
// themselves, and this is the one place where an engine value (an Amount, an AccountKey, a
// JournalEntrySpec) becomes a model field or comes back out of one. A value its model refuses is an
// error here; at a storage's edge it is a Corrupt failure (stored()), in the engine a refused
// posting.

#include "EntryLink.hpp"
#include "ledger/core/errors.h"
#include "ledger/core/types.h"
#include "ledger/engine/storage.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ledger::rows
{

// --- Engine values → models ---------------------------------------------------------------------

// An account with every field given (a new one: balance 0, seq 0, Open).
Result<AccountRow::CPtr> account(AccountId id, const AccountKey& key, Amount balance, Seq seq, ledger_api::AccountStatus status) noexcept;
// The same account after a posting, or with another status.
Result<AccountRow::CPtr> withBalance(const AccountRow& a, Amount balance, Seq seq) noexcept;
Result<AccountRow::CPtr> withStatus(const AccountRow& a, ledger_api::AccountStatus status) noexcept;

// The entry a spec posts (its links, transfers and postings are written apart).
Result<NewEntry::CPtr> newEntry(const JournalEntrySpec& spec, const std::string& requestHash, std::optional<JournalEntryId> reverses) noexcept;
Result<JournalEntryRow::CPtr> journalEntry(JournalEntryId id, const NewEntry& e) noexcept;
Result<StoredEntry::CPtr> storedEntry(const JournalEntryRow& e,
                                      const std::vector<EntryLink>& links,
                                      const std::vector<TransferRow>& transfers,
                                      const std::vector<PostingRow>& postings) noexcept;
Result<EntryLink::CPtr> entryLink(const Link& l) noexcept;

Result<NewTransfer::CPtr> newTransfer(JournalEntryId entry, AccountId from, AccountId to, Amount amount, const std::optional<std::string>& groupRef) noexcept;
Result<TransferRow::CPtr> transfer(TransferId id, const NewTransfer& t) noexcept;
Result<PostingRow::CPtr> posting(JournalEntryId entry, TransferId transfer, AccountId account, Seq seq, Amount amount, Amount balanceAfter) noexcept;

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

// A shared model by value (an array field of another model holds its elements by value).
template<class M>
Result<M> value(const Result<std::shared_ptr<const M>>& r) noexcept
{
  if (!r.value || !*r.value)
  {
    return Result<M>::fail(r.error.empty() ? "missing" : r.error);
  }
  return Result<M>::of(**r.value);
}

// --- Models → engine values ---------------------------------------------------------------------

// What a model holding money_type and currency is measured in (Account, AccountRow, UnitSum, …).
template<class M>
Unit unitOf(const M& m) noexcept
{
  return Unit{
    .moneyType = m.money_type(),
    .currency  = m.currency(),
  };
}

// What the engine and the templates name an account by (Account, AccountBalance, AccountRow).
template<class M>
AccountKey key(const M& account) noexcept
{
  return AccountKey{
    .type  = account.account_type(),
    .owner = account.owner_id().value(),
    .unit  = unitOf(account),
    .ref   = account.ref().value(),
  };
}

Link link(const EntryLink& l) noexcept;

} // namespace ledger::rows

namespace ledger
{

// A model built at a storage's edge: a row that breaks its model is Corrupt.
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
