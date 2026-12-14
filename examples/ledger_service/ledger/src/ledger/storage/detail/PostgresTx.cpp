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
#include "ledger/storage/detail/PostgresWrite.hpp"
#include "ledger/storage/detail/SqlppBoundary.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <utility>

#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

// `auto` in this file names only a sqlpp11 type (a statement, a query's result, one of its rows), whose
// name is the library's own operation.

namespace ledger::pg
{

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

StorageResult<WrittenJournalEntryData> PostgresTx::writeJournalEntry(const JournalEntryWriteData& write) noexcept
{
  return pg::writeJournalEntry(connection_, write);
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
