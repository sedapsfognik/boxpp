#include "support/MemoryTx.hpp"

#include "AccountDataValidator.hpp"
#include "JournalEntryDataValidator.hpp"
#include "NewTransferDataValidator.hpp"
#include "PostingDataValidator.hpp"
#include "TransferDataValidator.hpp"
#include "WrittenJournalEntryDataValidator.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/ExpectValid.hpp"
#include "support/MemoryRows.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace ledger
{

namespace
{

// A posting leg with the ids of its journal entry and transfer: always a valid PostingData.
PostingData postingOf(const PostingLegData& leg, const JournalEntryId& journalEntryId, const TransferId& transferId) noexcept
{
  const PostingData::Fields fields{
    .accountId      = leg.accountId(),
    .seq            = leg.seq(),
    .amount         = leg.amount(),
    .balanceAfter   = leg.balanceAfter(),
    .journalEntryId = journalEntryId,
    .transferId     = transferId,
  };

  return expectValid(PostingDataValidator::create(fields), "a posting");
}

// A journal entry as stored, before its links, transfers and postings: the one the engine writes
// (NewJournalEntryData) with its id.
JournalEntryData::Fields getJournalEntryFields(const NewJournalEntryData& journalEntry, const JournalEntryId& id) noexcept
{
  return JournalEntryData::Fields{
    .operationId            = journalEntry.operationId(),
    .operationVersion       = journalEntry.operationVersion(),
    .reasonId               = journalEntry.reasonId(),
    .service                = journalEntry.service(),
    .idempotencyKey         = journalEntry.idempotencyKey(),
    .reversesJournalEntryId = journalEntry.reversesJournalEntryId(),
    .actor                  = journalEntry.actor(),
    .comment                = journalEntry.comment(),
    .requestHash            = journalEntry.requestHash(),
    .metadata               = journalEntry.metadata(),
    .id                     = id,
    .links                  = {},
    .transfers              = {},
    .postings               = {},
  };
}

} // namespace

MemoryTx::MemoryTx(std::recursive_mutex& mutex, MemoryTables& tables) noexcept : lock_(mutex), tables_(tables)
{
}

MemoryTx::~MemoryTx() noexcept
{
  if (!done_)
  {
    undoAll();
  }
}

boxpp::StorageResult<AccountId> MemoryTx::resolveAccount(const Account& account) noexcept
{
  if (const AccountId* const known = boxpp::valueAt(tables_.accountIds, account))
  {
    return boxpp::StorageResult<AccountId>::of(*known);
  }

  const AccountId id = nextIdOf(tables_.accounts);
  tables_.accounts.insert_or_assign(id,
                                    expectValid(AccountDataValidator::create({
                                                  .moneyTypeId = account.moneyTypeId(),
                                                  .currencyId  = account.currencyId(),
                                                  .typeId      = account.typeId(),
                                                  .ownerId     = account.ownerId(),
                                                  .ref         = account.ref(),
                                                  .balance     = asCents(0),
                                                  .statusId    = AccountStatus::Open,
                                                  .id          = id,
                                                  .seq         = expectValid(Seq::create(std::uint64_t{0}), "a new account's seq"),
                                                }),
                                                "a new account"));

  tables_.accountIds.insert_or_assign(account, id);
  undo_.push_back(
    [this, account, id]() noexcept
    {
      tables_.accountIds.erase(account);
      tables_.accounts.erase(id);
    });

  return boxpp::StorageResult<AccountId>::of(id);
}

boxpp::StorageResult<std::vector<AccountData>> MemoryTx::resolveAndLockAccounts(const std::vector<Account>& accounts) noexcept
{
  std::vector<AccountId> ids;
  for (const Account& account : accounts)
  {
    const boxpp::StorageResult<AccountId> resolved = resolveAccount(account);
    const AccountId* const id                      = valueOf(resolved);
    if (!id)
    {
      return boxpp::StorageResult<std::vector<AccountData>>::ofError(errorOf(resolved));
    }

    ids.push_back(*id);
  }

  // Locked like any posting's accounts (lockAccounts, ascending ids), so injected failures apply.
  std::vector<AccountId> sortedIds = ids;
  std::sort(sortedIds.begin(), sortedIds.end());
  const boxpp::StorageResult<std::vector<AccountData>> locked = lockAccounts(sortedIds);
  const std::vector<AccountData>* const lockedRows            = valueOf(locked);
  if (!lockedRows)
  {
    return boxpp::StorageResult<std::vector<AccountData>>::ofError(errorOf(locked));
  }

  std::map<AccountId, AccountData> byId;
  for (const AccountData& row : *lockedRows)
  {
    byId.insert_or_assign(row.id(), row);
  }

  std::vector<AccountData> rows;
  for (const AccountId& id : ids)
  {
    const AccountData* const row = boxpp::valueAt(byId, id);
    if (!row)
    {
      return boxpp::StorageResult<std::vector<AccountData>>::ofError(missingRow("account", id.value()));
    }

    rows.push_back(*row);
  }

  return boxpp::StorageResult<std::vector<AccountData>>::of(std::move(rows));
}

boxpp::StorageResult<std::vector<AccountData>> MemoryTx::lockAccounts(const std::vector<AccountId>& sortedIds) noexcept
{
  if (tables_.injectedFailures > 0)
  {
    --tables_.injectedFailures;
    return boxpp::StorageResult<std::vector<AccountData>>::ofError(boxpp::StorageErrorType::Retryable, "injected deadlock");
  }

  std::vector<AccountData> locked;
  for (const AccountId& id : sortedIds)
  {
    const AccountData* const account = boxpp::valueAt(tables_.accounts, id);
    if (!account)
    {
      return boxpp::StorageResult<std::vector<AccountData>>::ofError(missingRow("account", id.value()));
    }

    locked.push_back(*account);
  }

  return boxpp::StorageResult<std::vector<AccountData>>::of(std::move(locked));
}

boxpp::StorageResult<std::optional<JournalEntryHeaderData>> MemoryTx::getByIdempotencyKey(const IdempotencyKey& key) noexcept
{
  const JournalEntryId* const id = boxpp::valueAt(tables_.journalEntryByIdempotencyKey, key);
  if (!id)
  {
    return boxpp::StorageResult<std::optional<JournalEntryHeaderData>>::of(std::nullopt);
  }

  const JournalEntryData* const journalEntry = boxpp::valueAt(tables_.journalEntries, *id);
  if (!journalEntry)
  {
    return boxpp::StorageResult<std::optional<JournalEntryHeaderData>>::ofError(missingRow("journal entry", id->value()));
  }

  return boxpp::StorageResult<std::optional<JournalEntryHeaderData>>::of(JournalEntryDataValidator::toJournalEntryHeaderData(*journalEntry));
}

boxpp::StorageResult<std::optional<JournalEntryId>> MemoryTx::getReversal(const JournalEntryId& id) noexcept
{
  return copyOf(tables_.reversalOf, id);
}

boxpp::StorageResult<std::vector<JournalEntryId>> MemoryTx::getJournalEntriesWithLink(const JournalEntryLink& link) noexcept
{
  return boxpp::StorageResult<std::vector<JournalEntryId>>::of(linkedTo(tables_.journalEntriesByLink, link));
}

boxpp::StorageResult<WrittenJournalEntryData> MemoryTx::writeJournalEntry(const JournalEntryWriteData& write) noexcept
{
  // The steps PostgreSQL runs in one statement, one after the other.
  const boxpp::StorageResult<JournalEntryId> inserted = insertJournalEntry(write.journalEntry());
  const JournalEntryId* const journalEntryId          = valueOf(inserted);
  if (!journalEntryId)
  {
    return boxpp::StorageResult<WrittenJournalEntryData>::ofError(errorOf(inserted));
  }

  if (!write.links().empty())
  {
    if (const boxpp::StorageResult<void> failure = insertLinks(*journalEntryId, write.links()); !failure.ok())
    {
      return boxpp::StorageResult<WrittenJournalEntryData>::ofError(errorOf(failure));
    }
  }

  std::vector<TransferId> transferIds;
  std::vector<PostingData> postings;
  for (const TransferWriteData& transfer : write.transfers())
  {
    const boxpp::StorageResult<TransferId> insertedTransfer = insertTransfer(expectValid(NewTransferDataValidator::create({
                                                                                           .journalEntryId = *journalEntryId,
                                                                                           .fromAccountId  = transfer.fromAccountId(),
                                                                                           .toAccountId    = transfer.toAccountId(),
                                                                                           .amount         = transfer.amount(),
                                                                                           .groupRef       = transfer.groupRef(),
                                                                                         }),
                                                                                         "a new transfer"));

    const TransferId* const transferId = valueOf(insertedTransfer);
    if (!transferId)
    {
      return boxpp::StorageResult<WrittenJournalEntryData>::ofError(errorOf(insertedTransfer));
    }

    transferIds.push_back(*transferId);
    postings.push_back(postingOf(transfer.debit(), *journalEntryId, *transferId));
    postings.push_back(postingOf(transfer.credit(), *journalEntryId, *transferId));
  }

  if (const boxpp::StorageResult<void> failure = insertPostings(postings); !failure.ok())
  {
    return boxpp::StorageResult<WrittenJournalEntryData>::ofError(errorOf(failure));
  }

  std::vector<AccountData> updated;
  std::vector<Seq> expectedSeqs;
  for (const AccountWriteData& account : write.accounts())
  {
    const AccountData* const stored = boxpp::valueAt(tables_.accounts, account.accountId());
    if (!stored)
    {
      return boxpp::StorageResult<WrittenJournalEntryData>::ofError(missingRow("account", account.accountId().value()));
    }

    AccountData::Fields fields = stored->fields();
    fields.balance             = account.balance();
    fields.seq                 = account.seq();
    updated.push_back(expectValid(AccountDataValidator::create(fields), "an account's write"));
    expectedSeqs.push_back(account.expectedSeq());
  }

  const boxpp::StorageResult<bool> wrote = updateAccounts(updated, expectedSeqs);
  const bool* const guarded              = valueOf(wrote);
  if (!guarded)
  {
    return boxpp::StorageResult<WrittenJournalEntryData>::ofError(errorOf(wrote));
  }

  if (!*guarded)
  {
    return boxpp::StorageResult<WrittenJournalEntryData>::ofError(boxpp::StorageErrorType::ConcurrencyViolation,
                                                                  "seq guard failed on one of the posting's ledger accounts");
  }

  for (const AccountWriteData& account : write.accounts())
  {
    if (account.close())
    {
      if (const boxpp::StorageResult<void> failure = closeAccount(account.accountId()); !failure.ok())
      {
        return boxpp::StorageResult<WrittenJournalEntryData>::ofError(errorOf(failure));
      }
    }
  }

  return boxpp::StorageResult<WrittenJournalEntryData>::of(expectValid(WrittenJournalEntryDataValidator::create({
                                                                         .journalEntryId = *journalEntryId,
                                                                         .transferIds    = std::move(transferIds),
                                                                       }),
                                                                       "a written journal entry"));
}

boxpp::StorageResult<JournalEntryId> MemoryTx::insertJournalEntry(const NewJournalEntryData& journalEntry) noexcept
{
  const std::optional<IdempotencyKey>& idempotencyKey         = journalEntry.idempotencyKey();
  const std::optional<JournalEntryId>& reversesJournalEntryId = journalEntry.reversesJournalEntryId();
  if (idempotencyKey && tables_.journalEntryByIdempotencyKey.contains(*idempotencyKey))
  {
    return boxpp::StorageResult<JournalEntryId>::ofError(boxpp::StorageErrorType::Duplicate, "duplicate idempotency key");
  }

  if (reversesJournalEntryId && tables_.reversalOf.contains(*reversesJournalEntryId))
  {
    return boxpp::StorageResult<JournalEntryId>::ofError(boxpp::StorageErrorType::Duplicate, "duplicate reversal");
  }

  const JournalEntryId id = nextIdOf(tables_.journalEntries);
  tables_.journalEntries.insert_or_assign(id, expectValid(JournalEntryDataValidator::create(getJournalEntryFields(journalEntry, id)), "a new journal entry"));
  if (idempotencyKey)
  {
    tables_.journalEntryByIdempotencyKey.insert_or_assign(*idempotencyKey, id);
  }

  if (reversesJournalEntryId)
  {
    tables_.reversalOf.insert_or_assign(*reversesJournalEntryId, id);
  }

  undo_.push_back(
    [this, idempotencyKey, reversesJournalEntryId, id]() noexcept
    {
      if (idempotencyKey)
      {
        tables_.journalEntryByIdempotencyKey.erase(*idempotencyKey);
      }

      if (reversesJournalEntryId)
      {
        tables_.reversalOf.erase(*reversesJournalEntryId);
      }

      tables_.journalEntries.erase(id);
    });

  return boxpp::StorageResult<JournalEntryId>::of(id);
}

boxpp::StorageResult<void> MemoryTx::insertLinks(const JournalEntryId& journalEntry, const std::vector<JournalEntryLink>& links) noexcept
{
  const JournalEntryData* const stored = boxpp::valueAt(tables_.journalEntries, journalEntry);
  if (!stored)
  {
    return boxpp::StorageResult<void>::ofError(missingRow("journal entry", journalEntry.value()));
  }

  // A journal entry carries a link once (PostgreSQL's primary key): a repeated one writes none.
  std::set<JournalEntryLink> carried(stored->links().begin(), stored->links().end());
  for (const JournalEntryLink& link : links)
  {
    if (!carried.insert(link).second)
    {
      return boxpp::StorageResult<void>::ofError(boxpp::StorageErrorType::Duplicate, "journal entry " + journalEntry.toString() + " already carries the link");
    }
  }

  // In the order PostgreSQL reads them back: type, then ref.
  JournalEntryData::Fields fields = stored->fields();
  fields.links.assign(carried.begin(), carried.end());
  replace(tables_.journalEntries, journalEntry, expectValid(JournalEntryDataValidator::create(fields), "a journal entry with its links"));
  for (const JournalEntryLink& link : links)
  {
    tables_.journalEntriesByLink.try_emplace(link).first->second.insert(journalEntry);
    undo_.push_back(
      [this, link, journalEntry]() noexcept
      {
        if (std::set<JournalEntryId>* const ids = boxpp::valueAt(tables_.journalEntriesByLink, link))
        {
          ids->erase(journalEntry);
          if (ids->empty())
          {
            tables_.journalEntriesByLink.erase(link);
          }
        }
      });
  }

  return boxpp::StorageResult<void>::of();
}

boxpp::StorageResult<TransferId> MemoryTx::insertTransfer(const NewTransferData& transfer) noexcept
{
  const JournalEntryId& journalEntryId = transfer.journalEntryId();
  const JournalEntryData* const stored = boxpp::valueAt(tables_.journalEntries, journalEntryId);
  if (!stored)
  {
    return boxpp::StorageResult<TransferId>::ofError(missingRow("journal entry", journalEntryId.value()));
  }

  const TransferId id = nextIdOf(tables_.transfers);

  const TransferData row = expectValid(TransferDataValidator::create({
                                         .journalEntryId = transfer.journalEntryId(),
                                         .fromAccountId  = transfer.fromAccountId(),
                                         .toAccountId    = transfer.toAccountId(),
                                         .amount         = transfer.amount(),
                                         .groupRef       = transfer.groupRef(),
                                         .id             = id,
                                       }),
                                       "a new transfer");

  JournalEntryData::Fields fields = stored->fields();
  fields.transfers.push_back(row);
  replace(tables_.journalEntries, journalEntryId, expectValid(JournalEntryDataValidator::create(fields), "a journal entry with its transfers"));
  tables_.transfers.insert_or_assign(id, row);
  undo_.push_back(
    [this, id]() noexcept
    {
      tables_.transfers.erase(id);
    });

  return boxpp::StorageResult<TransferId>::of(id);
}

boxpp::StorageResult<void> MemoryTx::insertPostings(const std::vector<PostingData>& postings) noexcept
{
  for (const PostingData& posting : postings)
  {
    const AccountId& accountId           = posting.accountId();
    const JournalEntryId& journalEntryId = posting.journalEntryId();
    const JournalEntryData* const stored = boxpp::valueAt(tables_.journalEntries, journalEntryId);
    if (!stored)
    {
      return boxpp::StorageResult<void>::ofError(missingRow("journal entry", journalEntryId.value()));
    }

    if (const std::vector<PostingData>* const ofAccount = boxpp::valueAt(tables_.postingsByAccount, accountId))
    {
      const PostingData* const latest = boxpp::lastOf(*ofAccount);
      if (latest && posting.seq().value() <= latest->seq().value())
      {
        return boxpp::StorageResult<void>::ofError(boxpp::StorageErrorType::Unavailable, "duplicate (account_id, seq)");
      }
    }

    JournalEntryData::Fields fields = stored->fields();
    fields.postings.push_back(posting);
    replace(tables_.journalEntries, journalEntryId, expectValid(JournalEntryDataValidator::create(fields), "a journal entry with its postings"));
    tables_.postingsByAccount.try_emplace(accountId).first->second.push_back(posting);
    undo_.push_back(
      [this, accountId]() noexcept
      {
        if (std::vector<PostingData>* const ofAccount = boxpp::valueAt(tables_.postingsByAccount, accountId))
        {
          if (!ofAccount->empty())
          {
            ofAccount->pop_back();
          }

          if (ofAccount->empty())
          {
            tables_.postingsByAccount.erase(accountId);
          }
        }
      });
  }

  return boxpp::StorageResult<void>::of();
}

boxpp::StorageResult<bool> MemoryTx::updateAccounts(const std::vector<AccountData>& updated, const std::vector<Seq>& expectedSeqs) noexcept
{
  if (updated.size() != expectedSeqs.size())
  {
    return boxpp::StorageResult<bool>::ofError(boxpp::StorageErrorType::Unavailable, "updateAccounts: one expected seq per account");
  }

  // Every guard first, like the one statement PostgreSQL runs: nothing is written when one fails.
  for (std::uint64_t index = 0; index < updated.size(); ++index)
  {
    const AccountId& id             = updated.at(index).id();
    const AccountData* const stored = boxpp::valueAt(tables_.accounts, id);
    if (!stored)
    {
      return boxpp::StorageResult<bool>::ofError(missingRow("account", id.value()));
    }

    if (stored->seq() != expectedSeqs.at(index))
    {
      return boxpp::StorageResult<bool>::of(false);
    }
  }

  for (const AccountData& account : updated)
  {
    const AccountData* const stored = boxpp::valueAt(tables_.accounts, account.id());
    if (!stored)
    {
      return boxpp::StorageResult<bool>::ofError(missingRow("account", account.id().value()));
    }

    // Balance and seq from the engine's model; what identifies the account and its status stay.
    AccountData::Fields fields = stored->fields();
    fields.balance             = account.balance();
    fields.seq                 = account.seq();
    replace(tables_.accounts, account.id(), expectValid(AccountDataValidator::create(fields), "an updated account"));
  }

  return boxpp::StorageResult<bool>::of(true);
}

boxpp::StorageResult<void> MemoryTx::closeAccount(const AccountId& id) noexcept
{
  const AccountData* const stored = boxpp::valueAt(tables_.accounts, id);
  if (!stored)
  {
    return boxpp::StorageResult<void>::ofError(missingRow("account", id.value()));
  }

  if (stored->statusId() != AccountStatus::Open)
  {
    return boxpp::StorageResult<void>::of();
  }

  AccountData::Fields fields = stored->fields();
  fields.statusId            = AccountStatus::Closed;
  replace(tables_.accounts, id, expectValid(AccountDataValidator::create(fields), "a closed account"));
  return boxpp::StorageResult<void>::of();
}

boxpp::StorageResult<std::optional<JournalEntryData>> MemoryTx::getJournalEntry(const JournalEntryId& id) noexcept
{
  return copyOf(tables_.journalEntries, id);
}

boxpp::StorageResult<std::optional<AccountData>> MemoryTx::getAccount(const AccountId& id) noexcept
{
  return copyOf(tables_.accounts, id);
}

boxpp::StorageResult<void> MemoryTx::commit() noexcept
{
  undo_.clear();
  done_ = true;
  return boxpp::StorageResult<void>::of();
}

boxpp::StorageResult<void> MemoryTx::rollback() noexcept
{
  undoAll();
  done_ = true;
  return boxpp::StorageResult<void>::of();
}

template<class Id, class Row>
void MemoryTx::replace(std::map<Id, Row>& table, const Id& id, const Row& next) noexcept
{
  if (const Row* const previous = boxpp::valueAt(table, id))
  {
    undo_.push_back(
      [&table, id, before = *previous]() noexcept
      {
        table.insert_or_assign(id, before);
      });
  }

  table.insert_or_assign(id, next);
}

void MemoryTx::undoAll() noexcept
{
  // In reverse order: each step undoes one insert or replacement, so the tables and their
  // indexes return to what they were before the transaction.
  for (auto it = undo_.rbegin(); it != undo_.rend(); ++it)
  {
    if (*it)
    {
      (*it)();
    }
  }

  undo_.clear();
}

// The two tables whose rows a transaction replaces.
template void MemoryTx::replace(std::map<AccountId, AccountData>&, const AccountId&, const AccountData&) noexcept;
template void MemoryTx::replace(std::map<JournalEntryId, JournalEntryData>&, const JournalEntryId&, const JournalEntryData&) noexcept;

} // namespace ledger
