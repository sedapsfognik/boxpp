#include "ledger/storage/PostgresStorage.hpp"

// Generated at build time from db/ledger/schema.sql: db::ledger::LedgerAccount, …
#include "AccountDataValidator.hpp"
#include "CheckpointDataValidator.hpp"
#include "JournalEntryHeaderDataValidator.hpp"
#include "MoneyConfigSumDataValidator.hpp"
#include "PostingDataValidator.hpp"
#include "TransferDataValidator.hpp"
#include "db/ledger.h"
#include "ledger/storage/RawSql.hpp"
#include "ledger/storage/detail/PostgresColumns.hpp"
#include "ledger/storage/detail/PostgresQueries.hpp"
#include "ledger/storage/detail/PostgresRows.hpp"
#include "ledger/storage/detail/PostgresTx.hpp"
#include "ledger/storage/detail/SqlppBoundary.hpp"

#include <chrono>
#include <map>
#include <string>
#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

// `auto` in this file names only a sqlpp11 type (a statement, a query's result, one of its rows), whose
// name is the library's own operation.

namespace ledger::pg
{

namespace
{

// MoneyConfigSumData's `sum` field: the aggregate's column takes the field's name, so the row reads into it.
SQLPP_ALIAS_PROVIDER(sum)
SQLPP_ALIAS_PROVIDER(latest)

// A connection from the source; a source that throws or lends nothing is a Failed result.
boxpp::StorageResult<Lease> borrow(const PostgresStorage::ConnectionSource& source) noexcept
{
  return guarded<Lease>(
    [&]
    {
      Lease lease = source ? source() : Lease{};
      return lease.connection ? boxpp::StorageResult<Lease>::of(std::move(lease))
                              : boxpp::StorageResult<Lease>::fail(boxpp::StorageFault::Failed, "no postgres connection");
    });
}

// `query` on a borrowed connection, guarded.
template<class T>
boxpp::StorageResult<T> withConnection(const PostgresStorage::ConnectionSource& source,
                                       const std::function<boxpp::StorageResult<T>(sqlpp::postgresql::connection&)>& query) noexcept
{
  const boxpp::StorageResult<Lease> lease         = borrow(source);
  sqlpp::postgresql::connection* const connection = lease.ok() ? lease.value->connection : nullptr;
  if (!connection)
  {
    return boxpp::StorageResult<T>::fail(failureOf(lease));
  }

  return guarded<T>(
    [&]
    {
      return query(*connection);
    });
}

// The same for a query that returns no value.
boxpp::StorageResult<void> withConnectionStatus(const PostgresStorage::ConnectionSource& source,
                                                const std::function<boxpp::StorageResult<void>(sqlpp::postgresql::connection&)>& query) noexcept
{
  const boxpp::StorageResult<Lease> lease         = borrow(source);
  sqlpp::postgresql::connection* const connection = lease.ok() ? lease.value->connection : nullptr;
  if (!connection)
  {
    return boxpp::StorageResult<void>::fail(failureOf(lease));
  }

  return guardedStatus(
    [&]
    {
      return query(*connection);
    });
}

// --- verifyCatalog: a catalog table as id → its columns, joined by '|' ---------------------------

std::map<std::int64_t, std::string> ownerTypeRows(const Catalog& catalog) noexcept
{
  std::map<std::int64_t, std::string> rows;
  for (const auto& [id, definition] : catalog.ownerTypes())
  {
    rows.insert_or_assign(enumAsBigint(id), definition.code().value() + "|" + (definition.has_owner_id() ? "1" : "0"));
  }

  return rows;
}

std::map<std::int64_t, std::string> storedOwnerTypeRows(sqlpp::postgresql::connection& connection)
{
  const db::ledger::LedgerOwnerType ownerTypes{};
  std::map<std::int64_t, std::string> rows;
  for (const auto& row : connection(sqlpp::select(ownerTypes.id, ownerTypes.code, ownerTypes.hasOwnerId).from(ownerTypes).unconditionally()))
  {
    rows.insert_or_assign(row.id.value(), row.code.value() + "|" + (row.hasOwnerId.value() ? "1" : "0"));
  }

  return rows;
}

std::map<std::int64_t, std::string> accountRefTypeRows(const Catalog& catalog) noexcept
{
  std::map<std::int64_t, std::string> rows;
  for (const auto& [id, definition] : catalog.accountRefTypes())
  {
    rows.insert_or_assign(enumAsBigint(id), definition.code().value());
  }

  return rows;
}

std::map<std::int64_t, std::string> storedAccountRefTypeRows(sqlpp::postgresql::connection& connection)
{
  const db::ledger::LedgerAccountRefType accountRefTypes{};
  std::map<std::int64_t, std::string> rows;
  for (const auto& row : connection(sqlpp::select(accountRefTypes.id, accountRefTypes.code).from(accountRefTypes).unconditionally()))
  {
    rows.insert_or_assign(row.id.value(), row.code.value());
  }

  return rows;
}

std::map<std::int64_t, std::string> linkTypeRows(const Catalog& catalog) noexcept
{
  std::map<std::int64_t, std::string> rows;
  for (const auto& [id, definition] : catalog.linkTypes())
  {
    rows.insert_or_assign(enumAsBigint(id), definition.code().value());
  }

  return rows;
}

std::map<std::int64_t, std::string> storedLinkTypeRows(sqlpp::postgresql::connection& connection)
{
  const db::ledger::LedgerLinkType linkTypes{};
  std::map<std::int64_t, std::string> rows;
  for (const auto& row : connection(sqlpp::select(linkTypes.id, linkTypes.code).from(linkTypes).unconditionally()))
  {
    rows.insert_or_assign(row.id.value(), row.code.value());
  }

  return rows;
}

std::map<std::int64_t, std::string> accountTypeRows(const Catalog& catalog) noexcept
{
  std::map<std::int64_t, std::string> rows;
  for (const auto& [id, definition] : catalog.accountTypes())
  {
    const std::optional<AccountRefType>& accountRefType = definition.ref_type_id();
    rows.insert_or_assign(enumAsBigint(id),
                          definition.code().value() + "|" + std::to_string(enumAsBigint(definition.owner_type_id())) + "|" +
                            (accountRefType ? std::to_string(enumAsBigint(*accountRefType)) : "NULL") + "|" + (definition.allow_negative() ? "1" : "0") + "|" +
                            definition.notes().value());
  }

  return rows;
}

std::map<std::int64_t, std::string> storedAccountTypeRows(sqlpp::postgresql::connection& connection)
{
  const db::ledger::LedgerAccountType accountTypes{};
  std::map<std::int64_t, std::string> rows;
  for (const auto& row : connection(
         sqlpp::select(accountTypes.id, accountTypes.code, accountTypes.ownerTypeId, accountTypes.refTypeId, accountTypes.allowNegative, accountTypes.notes)
           .from(accountTypes)
           .unconditionally()))
  {
    rows.insert_or_assign(row.id.value(),
                          row.code.value() + "|" + std::to_string(row.ownerTypeId.value()) + "|" +
                            (row.refTypeId.is_null() ? std::string("NULL") : std::to_string(row.refTypeId.value())) + "|" +
                            (row.allowNegative.value() ? "1" : "0") + "|" + row.notes.value());
  }

  return rows;
}

// What differs between the catalog's rows and the database's, added to `differences`.
void addDifferences(std::vector<std::string>& differences,
                    const std::string& what,
                    const std::map<std::int64_t, std::string>& expected,
                    const std::map<std::int64_t, std::string>& actual) noexcept
{
  for (const auto& [id, columns] : expected)
  {
    const std::string* const stored = boxpp::valueAt(actual, id);
    if (!stored)
    {
      differences.push_back(what + " " + std::to_string(id) + " missing in DB");
    }
    else if (*stored != columns)
    {
      differences.push_back(what + " " + std::to_string(id) + ": DB has '" + *stored + "', code has '" + columns + "'");
    }
  }

  for (const auto& [id, columns] : actual)
  {
    if (!expected.contains(id))
    {
      differences.push_back(what + " " + std::to_string(id) + " exists only in DB");
    }
  }
}

} // namespace

PostgresStorage::PostgresStorage(ConnectionSource source, ledger_api::DbLockTimeout dbLockTimeout) noexcept
  : source_(std::move(source))
  , dbLockTimeout_(std::move(dbLockTimeout))
{
}

boxpp::StorageResult<std::unique_ptr<StorageTx>> PostgresStorage::begin() noexcept
{
  boxpp::StorageResult<Lease> lease               = borrow(source_);
  sqlpp::postgresql::connection* const connection = lease.ok() ? lease.value->connection : nullptr;
  if (!connection)
  {
    return boxpp::StorageResult<std::unique_ptr<StorageTx>>::fail(failureOf(lease));
  }

  // BEGIN goes with the transaction's first statement (PostgresTx).
  return boxpp::StorageResult<std::unique_ptr<StorageTx>>::of(std::make_unique<PostgresTx>(std::move(*lease.value), *connection, dbLockTimeout_));
}

std::unique_ptr<StorageTx> PostgresStorage::join(sqlpp::postgresql::connection& callerConnection) noexcept
{
  return std::make_unique<PostgresTx>(callerConnection);
}

boxpp::StorageResult<std::optional<AccountData>> PostgresStorage::findAccount(const Account& account) noexcept
{
  return withConnection<std::optional<AccountData>>(source_,
                                                    [&](sqlpp::postgresql::connection& connection)
                                                    {
                                                      return accountWhereIdentity(connection, account);
                                                    });
}

boxpp::StorageResult<std::optional<AccountData>> PostgresStorage::account(const AccountId& id) noexcept
{
  return withConnection<std::optional<AccountData>>(source_,
                                                    [&](sqlpp::postgresql::connection& connection)
                                                    {
                                                      return accountWhereId(connection, id);
                                                    });
}

boxpp::StorageResult<std::vector<AccountData>> PostgresStorage::accountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept
{
  if (types.empty())
  {
    return boxpp::StorageResult<std::vector<AccountData>>::of({});
  }

  return withConnection<std::vector<AccountData>>(source_,
                                                  [&](sqlpp::postgresql::connection& connection)
                                                  {
                                                    const db::ledger::LedgerAccount accounts{};
                                                    std::vector<std::int64_t> typeIds;
                                                    for (const AccountType type : types)
                                                    {
                                                      typeIds.push_back(enumAsBigint(type));
                                                    }

                                                    return modelsFrom<AccountDataValidator>(
                                                      connection(sqlpp::select(sqlpp::all_of(accounts))
                                                                   .from(accounts)
                                                                   .where(accounts.ownerId == asBigint(owner) && accounts.typeId.in(sqlpp::value_list(typeIds)))
                                                                   .order_by(accounts.id.asc())),
                                                      "ledger_account");
                                                  });
}

boxpp::StorageResult<std::optional<JournalEntryData>> PostgresStorage::journalEntry(const JournalEntryId& id) noexcept
{
  return withConnection<std::optional<JournalEntryData>>(source_,
                                                         [&](sqlpp::postgresql::connection& connection)
                                                         {
                                                           return journalEntryWhereId(connection, id);
                                                         });
}

boxpp::StorageResult<std::vector<JournalEntryId>> PostgresStorage::journalEntriesByLink(const JournalEntryLink& link) noexcept
{
  return withConnection<std::vector<JournalEntryId>>(source_,
                                                     [&](sqlpp::postgresql::connection& connection)
                                                     {
                                                       const db::ledger::LedgerJournalEntryLink links{};
                                                       return journalEntryIdsFrom(
                                                         connection(sqlpp::select(links.journalEntryId)
                                                                      .from(links)
                                                                      .where(links.typeId == enumAsBigint(link.type_id()) && links.ref == link.ref().value())
                                                                      .order_by(links.journalEntryId.asc())));
                                                     });
}

boxpp::StorageResult<std::optional<JournalEntryId>> PostgresStorage::latestJournalEntryOf(const std::vector<AccountId>& accounts,
                                                                                          const LedgerOperation ledgerOperation) noexcept
{
  if (accounts.empty())
  {
    return boxpp::StorageResult<std::optional<JournalEntryId>>::of(std::nullopt);
  }

  return withConnection<std::optional<JournalEntryId>>(
    source_,
    [&](sqlpp::postgresql::connection& connection) -> boxpp::StorageResult<std::optional<JournalEntryId>>
    {
      const db::ledger::LedgerPosting postings{};
      const db::ledger::LedgerJournalEntry journalEntries{};
      auto found =
        connection(sqlpp::select(sqlpp::max(postings.journalEntryId).as(latest))
                     .from(postings.join(journalEntries).on(journalEntries.id == postings.journalEntryId))
                     .where(postings.accountId.in(sqlpp::value_list(asBigints(accounts))) && journalEntries.operationId == enumAsBigint(ledgerOperation)));
      const auto* const row = firstRow(found);
      if (!row || row->latest.is_null())
      {
        return boxpp::StorageResult<std::optional<JournalEntryId>>::of(std::nullopt);
      }

      const boxpp::StorageResult<JournalEntryId> id = idFrom<JournalEntryId>(row->latest.value(), "ledger_posting");
      return id.ok() ? boxpp::StorageResult<std::optional<JournalEntryId>>::of(*id.value)
                     : boxpp::StorageResult<std::optional<JournalEntryId>>::fail(failureOf(id));
    });
}

boxpp::StorageResult<std::vector<TransferData>> PostgresStorage::transfersOf(const AccountId& account, const std::uint64_t limit) noexcept
{
  return withConnection<std::vector<TransferData>>(source_,
                                                   [&](sqlpp::postgresql::connection& connection)
                                                   {
                                                     // Through the account's postings (one per transfer it is in, indexed by account and seq), so
                                                     // ledger_transfer needs no index per side, which every transfer would pay for.
                                                     const db::ledger::LedgerTransfer transfers{};
                                                     const db::ledger::LedgerPosting postings{};
                                                     return modelsFrom<TransferDataValidator>(
                                                       connection(sqlpp::select(sqlpp::all_of(transfers))
                                                                    .from(postings.join(transfers).on(transfers.id == postings.transferId))
                                                                    .where(postings.accountId == asBigint(account))
                                                                    .order_by(postings.seq.asc())
                                                                    .limit(limit)),
                                                       "ledger_transfer");
                                                   });
}

boxpp::StorageResult<std::vector<AccountData>> PostgresStorage::accountsAfter(const std::optional<AccountId>& afterId, const std::uint64_t limit) noexcept
{
  return withConnection<std::vector<AccountData>>(
    source_,
    [&](sqlpp::postgresql::connection& connection)
    {
      const db::ledger::LedgerAccount accounts{};
      return modelsFrom<AccountDataValidator>(
        connection(
          sqlpp::select(sqlpp::all_of(accounts)).from(accounts).where(accounts.id > exclusiveLowerBound(afterId)).order_by(accounts.id.asc()).limit(limit)),
        "ledger_account");
    });
}

boxpp::StorageResult<std::vector<JournalEntryData>> PostgresStorage::journalEntriesAfter(const std::optional<JournalEntryId>& afterId,
                                                                                         const std::uint64_t limit) noexcept
{
  return withConnection<std::vector<JournalEntryData>>(
    source_,
    [&](sqlpp::postgresql::connection& connection) -> boxpp::StorageResult<std::vector<JournalEntryData>>
    {
      const db::ledger::LedgerJournalEntry journalEntries{};
      const boxpp::StorageResult<std::vector<JournalEntryHeaderData>> headers =
        modelsFrom<JournalEntryHeaderDataValidator>(connection(sqlpp::select(sqlpp::all_of(journalEntries))
                                                                 .from(journalEntries)
                                                                 .where(journalEntries.id > exclusiveLowerBound(afterId))
                                                                 .order_by(journalEntries.id.asc())
                                                                 .limit(limit)),
                                                    "ledger_journal_entry");
      return headers.ok() ? withParts(connection, *headers.value) : boxpp::StorageResult<std::vector<JournalEntryData>>::fail(failureOf(headers));
    });
}

boxpp::StorageResult<std::vector<MoneyConfigSumData>> PostgresStorage::balanceSumsByMoneyConfig() noexcept
{
  return withConnection<std::vector<MoneyConfigSumData>>(
    source_,
    [&](sqlpp::postgresql::connection& connection)
    {
      const db::ledger::LedgerAccount accounts{};
      return modelsFrom<MoneyConfigSumDataValidator>(connection(sqlpp::select(accounts.moneyTypeId, accounts.currencyId, sqlpp::sum(accounts.balance).as(sum))
                                                                  .from(accounts)
                                                                  .unconditionally()
                                                                  .group_by(accounts.moneyTypeId, accounts.currencyId)
                                                                  .order_by(accounts.moneyTypeId.asc(), accounts.currencyId.asc())),
                                                     "ledger_account (sum by money config)");
    });
}

boxpp::StorageResult<std::vector<MoneyConfigSumData>> PostgresStorage::balanceSumsOfType(const AccountType type) noexcept
{
  return withConnection<std::vector<MoneyConfigSumData>>(
    source_,
    [&](sqlpp::postgresql::connection& connection)
    {
      const db::ledger::LedgerAccount accounts{};
      return modelsFrom<MoneyConfigSumDataValidator>(connection(sqlpp::select(accounts.moneyTypeId, accounts.currencyId, sqlpp::sum(accounts.balance).as(sum))
                                                                  .from(accounts)
                                                                  .where(accounts.typeId == enumAsBigint(type))
                                                                  .group_by(accounts.moneyTypeId, accounts.currencyId)
                                                                  .order_by(accounts.moneyTypeId.asc(), accounts.currencyId.asc())),
                                                     "ledger_account (sum by money config)");
    });
}

boxpp::StorageResult<std::vector<CheckpointData>> PostgresStorage::checkpointsOf(const std::vector<AccountId>& accounts) noexcept
{
  if (accounts.empty())
  {
    return boxpp::StorageResult<std::vector<CheckpointData>>::of({});
  }

  return withConnection<std::vector<CheckpointData>>(
    source_,
    [&](sqlpp::postgresql::connection& connection)
    {
      const db::ledger::LedgerReconciliationCheckpoint checkpoints{};
      return modelsFrom<CheckpointDataValidator>(
        connection(sqlpp::select(sqlpp::all_of(checkpoints)).from(checkpoints).where(checkpoints.accountId.in(sqlpp::value_list(asBigints(accounts))))),
        "ledger_reconciliation_checkpoint");
    });
}

boxpp::StorageResult<std::vector<PostingData>> PostgresStorage::postingsSinceCheckpoints(const std::vector<AccountId>& accounts) noexcept
{
  if (accounts.empty())
  {
    return boxpp::StorageResult<std::vector<PostingData>>::of({});
  }

  return withConnection<std::vector<PostingData>>(source_,
                                                  [&](sqlpp::postgresql::connection& connection)
                                                  {
                                                    const db::ledger::LedgerPosting postings{};
                                                    const db::ledger::LedgerReconciliationCheckpoint checkpoints{};
                                                    return modelsFrom<PostingDataValidator>(
                                                      connection(sqlpp::select(sqlpp::all_of(postings))
                                                                   .from(postings.left_outer_join(checkpoints).on(checkpoints.accountId == postings.accountId))
                                                                   .where(postings.accountId.in(sqlpp::value_list(asBigints(accounts))) &&
                                                                          (checkpoints.verifiedSeq.is_null() || postings.seq > checkpoints.verifiedSeq))
                                                                   .order_by(postings.accountId.asc(), postings.seq.asc())),
                                                      "ledger_posting");
                                                  });
}

boxpp::StorageResult<void> PostgresStorage::saveCheckpoints(const std::vector<CheckpointData>& checkpoints) noexcept
{
  if (checkpoints.empty())
  {
    return boxpp::StorageResult<void>::of();
  }

  // One statement for the batch. sqlpp11 has no multi-row upsert, so it is text: only integers
  // from validated models go in it.
  std::string rows;
  for (const CheckpointData& checkpoint : checkpoints)
  {
    rows += (rows.empty() ? "(" : ", (") + std::to_string(asBigint(checkpoint.account_id())) + ", " + std::to_string(asBigint(checkpoint.verified_seq())) +
            ", " + std::to_string(checkpoint.verified_balance().value()) + ")";
  }

  const std::string sql = "INSERT INTO ledger_reconciliation_checkpoint (account_id, verified_seq, verified_balance) VALUES " + rows +
                          " ON CONFLICT (account_id) DO UPDATE SET verified_seq = EXCLUDED.verified_seq,"
                          " verified_balance = EXCLUDED.verified_balance, verified_at = now()";
  return withConnectionStatus(source_,
                              [&](sqlpp::postgresql::connection& connection) -> boxpp::StorageResult<void>
                              {
                                return execute(connection, sql);
                              });
}

boxpp::StorageResult<std::vector<std::string>> PostgresStorage::verifyCatalog(const Catalog& catalog) noexcept
{
  return withConnection<std::vector<std::string>>(source_,
                                                  [&](sqlpp::postgresql::connection& connection)
                                                  {
                                                    std::vector<std::string> differences;
                                                    addDifferences(differences, "owner type", ownerTypeRows(catalog), storedOwnerTypeRows(connection));
                                                    addDifferences(
                                                      differences, "account ref type", accountRefTypeRows(catalog), storedAccountRefTypeRows(connection));
                                                    addDifferences(differences, "link type", linkTypeRows(catalog), storedLinkTypeRows(connection));
                                                    addDifferences(differences, "account type", accountTypeRows(catalog), storedAccountTypeRows(connection));
                                                    return boxpp::StorageResult<std::vector<std::string>>::of(std::move(differences));
                                                  });
}

} // namespace ledger::pg
