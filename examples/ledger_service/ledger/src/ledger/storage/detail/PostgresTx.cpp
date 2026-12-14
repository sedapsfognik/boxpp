#include "ledger/storage/detail/PostgresTx.hpp"

// Generated at build time from db/ledger/schema.sql: db::ledger::LedgerAccount, …
#include "AccountDataValidator.hpp"
#include "JournalEntryHeaderDataValidator.hpp"
#include "db/ledger.h"
#include "ledger/core/StorageFailures.hpp"
#include "ledger/core/StorageResultAccess.hpp"
#include "ledger/storage/RawSql.hpp"
#include "ledger/storage/detail/PostgresColumns.hpp"
#include "ledger/storage/detail/PostgresQueries.hpp"
#include "ledger/storage/detail/PostgresRows.hpp"
#include "ledger/storage/detail/SqlppBoundary.hpp"

#include <chrono>
#include <cstdint>
#include <utility>

#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

// `auto` in this file names only a sqlpp11 type (a statement, a query's result, one of its rows), whose
// name is the library's own operation.

namespace ledger::pg
{

namespace
{

// The journal entry's row, inserted; its id. Throws what sqlpp11 throws: call it inside guarded().
StorageResult<JournalEntryId> insertJournalEntryRow(sqlpp::postgresql::connection& connection, const NewJournalEntryData& journalEntry)
{
  const db::ledger::LedgerJournalEntry journalEntries{};
  auto created          = connection(sqlpp::postgresql::insert_into(journalEntries)
                              .set(journalEntries.operationId            = enumAsBigint(journalEntry.operation_id()),
                                   journalEntries.operationVersion       = std::int64_t{journalEntry.operation_version().value()},
                                   journalEntries.reasonId               = enumAsBigint(journalEntry.reason_id()),
                                   journalEntries.service                = journalEntry.service().value(),
                                   journalEntries.idempotencyKey         = textOrNull(journalEntry.idempotency_key()),
                                   journalEntries.requestHash            = journalEntry.request_hash().value(),
                                   journalEntries.metadata               = textOrNull(journalEntry.metadata()),
                                   journalEntries.reversesJournalEntryId = idOrNull(journalEntry.reverses_journal_entry_id()),
                                   journalEntries.actor                  = textOrNull(journalEntry.actor()),
                                   journalEntries.comment                = textOrNull(journalEntry.comment()))
                              .returning(journalEntries.id));
  const auto* const row = firstRow(created);
  return row ? idFrom<JournalEntryId>(row->id.value(), "ledger_journal_entry")
             : StorageResult<JournalEntryId>::fail(StorageFault::Failed, "the journal entry's INSERT returned no id");
}

} // namespace

PostgresTx::PostgresTx(Lease lease, sqlpp::postgresql::connection& connection) noexcept : lease_(std::move(lease)), connection_(connection), owned_(true)
{
}

PostgresTx::PostgresTx(sqlpp::postgresql::connection& connection) noexcept : connection_(connection), owned_(false)
{
}

PostgresTx::~PostgresTx() noexcept
{
  if (owned_ && !done_)
  {
    execute(connection_, "ROLLBACK"); // nothing to do if it fails: the connection's transaction is lost either way
  }
}

StorageResult<AccountId> PostgresTx::resolveAccount(const Account& account) noexcept
{
  return guarded<AccountId>(
    [&]
    {
      return accountIdCreatingIt(connection_, account);
    });
}

StorageResult<std::vector<AccountData>> PostgresTx::lockAccounts(const std::vector<AccountId>& sortedIds) noexcept
{
  if (sortedIds.empty())
  {
    return StorageResult<std::vector<AccountData>>::of({});
  }
  return guarded<std::vector<AccountData>>(
    [&]
    {
      const db::ledger::LedgerAccount accounts{};
      return modelsFrom<AccountDataValidator>(connection_(sqlpp::select(sqlpp::all_of(accounts))
                                                            .from(accounts)
                                                            .where(accounts.id.in(sqlpp::value_list(asBigints(sortedIds))))
                                                            .order_by(accounts.id.asc())
                                                            .for_update()),
                                              "ledger_account");
    });
}

StorageResult<std::optional<JournalEntryHeaderData>> PostgresTx::findByIdempotencyKey(const IdempotencyKey& key) noexcept
{
  return guarded<std::optional<JournalEntryHeaderData>>(
    [&]
    {
      const db::ledger::LedgerJournalEntry journalEntries{};
      return firstModel<JournalEntryHeaderDataValidator>(
        connection_(sqlpp::select(sqlpp::all_of(journalEntries)).from(journalEntries).where(journalEntries.idempotencyKey == key.value()).for_update()),
        "ledger_journal_entry");
    });
}

StorageResult<std::optional<JournalEntryId>> PostgresTx::findReversalOf(const JournalEntryId& id) noexcept
{
  return guarded<std::optional<JournalEntryId>>(
    [&]() -> StorageResult<std::optional<JournalEntryId>>
    {
      const db::ledger::LedgerJournalEntry journalEntries{};
      auto found = connection_(sqlpp::select(journalEntries.id).from(journalEntries).where(journalEntries.reversesJournalEntryId == asBigint(id)).for_update());
      const auto* const row = firstRow(found);
      if (!row)
      {
        return StorageResult<std::optional<JournalEntryId>>::of(std::nullopt);
      }
      const StorageResult<JournalEntryId> reversal = idFrom<JournalEntryId>(row->id.value(), "ledger_journal_entry");
      return reversal.ok() ? StorageResult<std::optional<JournalEntryId>>::of(*reversal.value)
                           : StorageResult<std::optional<JournalEntryId>>::fail(failureOf(reversal));
    });
}

StorageResult<std::vector<JournalEntryId>> PostgresTx::journalEntriesWithLink(const JournalEntryLink& link) noexcept
{
  return guarded<std::vector<JournalEntryId>>(
    [&]
    {
      const db::ledger::LedgerJournalEntryLink links{};
      return journalEntryIdsFrom(connection_(sqlpp::select(links.journalEntryId)
                                               .from(links)
                                               .where(links.typeId == enumAsBigint(link.type_id()) && links.ref == link.ref().value())
                                               .order_by(links.journalEntryId.asc())
                                               .for_update()));
    });
}

StorageResult<JournalEntryId> PostgresTx::insertJournalEntry(const NewJournalEntryData& journalEntry) noexcept
{
  // In PostgreSQL a failed statement aborts the whole transaction, but the engine still reads
  // after a duplicate key (to answer AlreadyPosted / IdempotencyConflict): the insert runs in a
  // savepoint, so only the insert is undone.
  if (const StorageStatus failure = execute(connection_, "SAVEPOINT ledger_entry"))
  {
    return StorageResult<JournalEntryId>::fail(*failure);
  }
  const StorageResult<JournalEntryId> inserted = guarded<JournalEntryId>(
    [&]
    {
      return insertJournalEntryRow(connection_, journalEntry);
    });
  if (inserted.ok())
  {
    const StorageStatus released = execute(connection_, "RELEASE SAVEPOINT ledger_entry");
    return released ? StorageResult<JournalEntryId>::fail(*released) : inserted;
  }
  if (inserted.failure && inserted.failure->fault() == StorageFault::Duplicate)
  {
    if (const StorageStatus failure = execute(connection_, "ROLLBACK TO SAVEPOINT ledger_entry"))
    {
      return StorageResult<JournalEntryId>::fail(*failure);
    }
  }
  return inserted;
}

StorageStatus PostgresTx::insertLinks(const JournalEntryId& journalEntry, const std::vector<JournalEntryLink>& links) noexcept
{
  if (links.empty())
  {
    return std::nullopt;
  }
  return guardedStatus(
    [&]() -> StorageStatus
    {
      const db::ledger::LedgerJournalEntryLink linkTable{};
      auto insert = sqlpp::insert_into(linkTable).columns(linkTable.journalEntryId, linkTable.typeId, linkTable.ref);
      for (const JournalEntryLink& link : links)
      {
        insert.values.add(
          linkTable.journalEntryId = asBigint(journalEntry), linkTable.typeId = enumAsBigint(link.type_id()), linkTable.ref = link.ref().value());
      }
      connection_(insert);
      return std::nullopt;
    });
}

StorageResult<TransferId> PostgresTx::insertTransfer(const NewTransferData& transfer) noexcept
{
  return guarded<TransferId>(
    [&]() -> StorageResult<TransferId>
    {
      const db::ledger::LedgerTransfer transfers{};
      auto created          = connection_(sqlpp::postgresql::insert_into(transfers)
                                   .set(transfers.journalEntryId = asBigint(transfer.journal_entry_id()),
                                        transfers.fromAccountId  = asBigint(transfer.from_account_id()),
                                        transfers.toAccountId    = asBigint(transfer.to_account_id()),
                                        transfers.amount         = transfer.amount().value(),
                                        transfers.groupRef       = textOrNull(transfer.group_ref()))
                                   .returning(transfers.id));
      const auto* const row = firstRow(created);
      return row ? idFrom<TransferId>(row->id.value(), "ledger_transfer")
                 : StorageResult<TransferId>::fail(StorageFault::Failed, "the transfer's INSERT returned no id");
    });
}

StorageStatus PostgresTx::insertPostings(const std::vector<PostingData>& postings) noexcept
{
  if (postings.empty())
  {
    return std::nullopt;
  }
  return guardedStatus(
    [&]() -> StorageStatus
    {
      const db::ledger::LedgerPosting postingTable{};
      auto insert =
        sqlpp::insert_into(postingTable)
          .columns(
            postingTable.journalEntryId, postingTable.transferId, postingTable.accountId, postingTable.seq, postingTable.amount, postingTable.balanceAfter);
      for (const PostingData& posting : postings)
      {
        insert.values.add(postingTable.journalEntryId = asBigint(posting.journal_entry_id()),
                          postingTable.transferId     = asBigint(posting.transfer_id()),
                          postingTable.accountId      = asBigint(posting.account_id()),
                          postingTable.seq            = asBigint(posting.seq()),
                          postingTable.amount         = posting.amount().value(),
                          postingTable.balanceAfter   = posting.balance_after().value());
      }
      connection_(insert);
      return std::nullopt;
    });
}

StorageResult<bool> PostgresTx::updateAccount(const AccountData& updated, const Seq& expectedSeq) noexcept
{
  return guarded<bool>(
    [&]
    {
      const db::ledger::LedgerAccount accounts{};
      return StorageResult<bool>::of(connection_(sqlpp::update(accounts)
                                                   .set(accounts.balance = updated.balance().value(), accounts.seq = asBigint(updated.seq()))
                                                   .where(accounts.id == asBigint(updated.id()) && accounts.seq == asBigint(expectedSeq))) == 1);
    });
}

StorageStatus PostgresTx::closeAccount(const AccountId& id) noexcept
{
  return guardedStatus(
    [&]() -> StorageStatus
    {
      const db::ledger::LedgerAccount accounts{};
      connection_(sqlpp::update(accounts)
                    .set(accounts.statusId = enumAsBigint(AccountStatus::Closed), accounts.closedAt = std::chrono::system_clock::now())
                    .where(accounts.id == asBigint(id) && accounts.statusId == enumAsBigint(AccountStatus::Open)));
      return std::nullopt;
    });
}

StorageResult<std::optional<JournalEntryData>> PostgresTx::loadJournalEntry(const JournalEntryId& id) noexcept
{
  return guarded<std::optional<JournalEntryData>>(
    [&]
    {
      return journalEntryWhereId(connection_, id);
    });
}

StorageResult<std::optional<AccountData>> PostgresTx::loadAccount(const AccountId& id) noexcept
{
  return guarded<std::optional<AccountData>>(
    [&]
    {
      return accountWhereId(connection_, id);
    });
}

StorageStatus PostgresTx::commit() noexcept
{
  if (!owned_)
  {
    return storageFailure(StorageFault::Failed, "a joined transaction is committed by its owner");
  }
  done_ = true;
  return execute(connection_, "COMMIT");
}

StorageStatus PostgresTx::rollback() noexcept
{
  if (!owned_)
  {
    return storageFailure(StorageFault::Failed, "a joined transaction is rolled back by its owner");
  }
  done_ = true;
  return execute(connection_, "ROLLBACK");
}

} // namespace ledger::pg
