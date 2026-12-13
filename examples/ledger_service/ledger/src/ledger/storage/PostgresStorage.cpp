#include "ledger/storage/PostgresStorage.hpp"

// Generated at build time from db/ledger/schema.sql: db::ledger::LedgerAccount, …
#include "AccountDataValidator.hpp"
#include "CheckpointDataValidator.hpp"
#include "JournalEntryHeaderDataValidator.hpp"
#include "MoneyConfigSumDataValidator.hpp"
#include "PostingDataValidator.hpp"
#include "TransferDataValidator.hpp"
#include "db/ledger.h"
#include "ledger/core/Amount.hpp"
#include "ledger/core/StorageResultAccess.hpp"
#include "ledger/storage/RawSql.hpp"
#include "ledger/storage/detail/PostgresColumns.hpp"
#include "ledger/storage/detail/PostgresQueries.hpp"
#include "ledger/storage/detail/PostgresRows.hpp"
#include "ledger/storage/detail/PostgresTx.hpp"
#include "ledger/storage/detail/SqlppBoundary.hpp"

#include <chrono>
#include <map>
#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

namespace ledger::pg
{

namespace
{

// MoneyConfigSumData's `sum` field: the aggregate's column takes the field's name, so the row reads into it.
SQLPP_ALIAS_PROVIDER(sum)
SQLPP_ALIAS_PROVIDER(latest)

// A connection from the source; a source that throws or lends nothing is a Failed result.
StorageResult<Lease> borrow(const PostgresStorage::ConnectionSource& source) noexcept
{
  return guarded<Lease>(
    [&]
    {
      Lease lease = source ? source() : Lease{};
      return lease.conn ? StorageResult<Lease>::of(std::move(lease)) : StorageResult<Lease>::fail(StorageFault::Failed, "no postgres connection");
    });
}

// `query` on a borrowed connection, guarded.
template<class T>
StorageResult<T> withConnection(const PostgresStorage::ConnectionSource& source,
                                const std::function<StorageResult<T>(sqlpp::postgresql::connection&)>& query) noexcept
{
  const auto lease                                = borrow(source);
  sqlpp::postgresql::connection* const connection = lease.ok() ? lease.value->conn : nullptr;
  if (!connection)
  {
    return StorageResult<T>::fail(failureOf(lease));
  }
  return guarded<T>(
    [&]
    {
      return query(*connection);
    });
}

// The same for a query that returns no value.
StorageStatus withConnectionStatus(const PostgresStorage::ConnectionSource& source,
                                   const std::function<StorageStatus(sqlpp::postgresql::connection&)>& query) noexcept
{
  const auto lease                                = borrow(source);
  sqlpp::postgresql::connection* const connection = lease.ok() ? lease.value->conn : nullptr;
  if (!connection)
  {
    return failureOf(lease);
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
  for (const auto& [id, def] : catalog.ownerTypes())
  {
    rows.insert_or_assign(col(id), def.code().value() + "|" + (def.has_owner_id() ? "1" : "0"));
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

std::map<std::int64_t, std::string> refTypeRows(const Catalog& catalog) noexcept
{
  std::map<std::int64_t, std::string> rows;
  for (const auto& [id, def] : catalog.refTypes())
  {
    rows.insert_or_assign(col(id), def.code().value());
  }
  return rows;
}

std::map<std::int64_t, std::string> storedRefTypeRows(sqlpp::postgresql::connection& connection)
{
  const db::ledger::LedgerRefType refTypes{};
  std::map<std::int64_t, std::string> rows;
  for (const auto& row : connection(sqlpp::select(refTypes.id, refTypes.code).from(refTypes).unconditionally()))
  {
    rows.insert_or_assign(row.id.value(), row.code.value());
  }
  return rows;
}

std::map<std::int64_t, std::string> linkTypeRows(const Catalog& catalog) noexcept
{
  std::map<std::int64_t, std::string> rows;
  for (const auto& [id, def] : catalog.linkTypes())
  {
    rows.insert_or_assign(col(id), def.code().value());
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
  for (const auto& [id, def] : catalog.accountTypes())
  {
    const auto& refType = def.ref_type_id();
    rows.insert_or_assign(col(id),
                          def.code().value() + "|" + std::to_string(col(def.owner_type_id())) + "|" + (refType ? std::to_string(col(*refType)) : "NULL") + "|" +
                            (def.allow_negative() ? "1" : "0") + "|" + def.notes().value());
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
    const auto* const stored = boxpp::valueAt(actual, id);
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

PostgresStorage::PostgresStorage(ConnectionSource source) noexcept : source_(std::move(source))
{
}

StorageResult<std::unique_ptr<StorageTx>> PostgresStorage::begin() noexcept
{
  auto lease                                      = borrow(source_);
  sqlpp::postgresql::connection* const connection = lease.ok() ? lease.value->conn : nullptr;
  if (!connection)
  {
    return StorageResult<std::unique_ptr<StorageTx>>::fail(failureOf(lease));
  }
  if (const auto failure = execute(*connection, "BEGIN"))
  {
    return StorageResult<std::unique_ptr<StorageTx>>::fail(*failure);
  }
  return StorageResult<std::unique_ptr<StorageTx>>::of(std::make_unique<PostgresTx>(std::move(*lease.value), *connection));
}

std::unique_ptr<StorageTx> PostgresStorage::join(sqlpp::postgresql::connection& callerConnection) noexcept
{
  return std::make_unique<PostgresTx>(callerConnection);
}

StorageResult<std::optional<AccountData>> PostgresStorage::findAccount(const Account& account) noexcept
{
  return withConnection<std::optional<AccountData>>(source_,
                                                    [&](sqlpp::postgresql::connection& connection)
                                                    {
                                                      return accountWhereIdentity(connection, account);
                                                    });
}

StorageResult<std::optional<AccountData>> PostgresStorage::account(const AccountId& id) noexcept
{
  return withConnection<std::optional<AccountData>>(source_,
                                                    [&](sqlpp::postgresql::connection& connection)
                                                    {
                                                      return accountWhereId(connection, id);
                                                    });
}

StorageResult<std::vector<AccountData>> PostgresStorage::accountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept
{
  if (types.empty())
  {
    return StorageResult<std::vector<AccountData>>::of({});
  }
  return withConnection<std::vector<AccountData>>(source_,
                                                  [&](sqlpp::postgresql::connection& connection)
                                                  {
                                                    const db::ledger::LedgerAccount accounts{};
                                                    std::vector<std::int64_t> typeIds;
                                                    for (const auto type : types)
                                                    {
                                                      typeIds.push_back(col(type));
                                                    }
                                                    return modelsFrom<AccountDataValidator>(
                                                      connection(sqlpp::select(sqlpp::all_of(accounts))
                                                                   .from(accounts)
                                                                   .where(accounts.ownerId == big(owner) && accounts.typeId.in(sqlpp::value_list(typeIds)))
                                                                   .order_by(accounts.id.asc())),
                                                      "ledger_account");
                                                  });
}

StorageResult<std::optional<JournalEntryData>> PostgresStorage::journalEntry(const JournalEntryId& id) noexcept
{
  return withConnection<std::optional<JournalEntryData>>(source_,
                                                         [&](sqlpp::postgresql::connection& connection)
                                                         {
                                                           return journalEntryWhereId(connection, id);
                                                         });
}

StorageResult<std::vector<JournalEntryId>> PostgresStorage::journalEntriesByLink(const JournalEntryLink& link) noexcept
{
  return withConnection<std::vector<JournalEntryId>>(source_,
                                                     [&](sqlpp::postgresql::connection& connection)
                                                     {
                                                       const db::ledger::LedgerJournalEntryLink links{};
                                                       return journalEntryIdsFrom(
                                                         connection(sqlpp::select(links.journalEntryId)
                                                                      .from(links)
                                                                      .where(links.typeId == col(link.type_id()) && links.ref == link.ref().value())
                                                                      .order_by(links.journalEntryId.asc())));
                                                     });
}

StorageResult<std::optional<JournalEntryId>> PostgresStorage::latestJournalEntryOf(const std::vector<AccountId>& accounts,
                                                                                   const JournalTemplate journalTemplate) noexcept
{
  if (accounts.empty())
  {
    return StorageResult<std::optional<JournalEntryId>>::of(std::nullopt);
  }
  return withConnection<std::optional<JournalEntryId>>(
    source_,
    [&](sqlpp::postgresql::connection& connection) -> StorageResult<std::optional<JournalEntryId>>
    {
      const db::ledger::LedgerPosting postings{};
      const db::ledger::LedgerJournalEntry journalEntries{};
      auto found            = connection(sqlpp::select(sqlpp::max(postings.journalEntryId).as(latest))
                                .from(postings.join(journalEntries).on(journalEntries.id == postings.journalEntryId))
                                .where(postings.accountId.in(sqlpp::value_list(bigs(accounts))) && journalEntries.templateId == col(journalTemplate)));
      const auto* const row = firstRow(found);
      if (!row || row->latest.is_null())
      {
        return StorageResult<std::optional<JournalEntryId>>::of(std::nullopt);
      }
      const auto id = idFrom<JournalEntryId>(row->latest.value(), "ledger_posting");
      return id.ok() ? StorageResult<std::optional<JournalEntryId>>::of(*id.value) : StorageResult<std::optional<JournalEntryId>>::fail(failureOf(id));
    });
}

StorageResult<std::vector<TransferData>> PostgresStorage::transfersOf(const AccountId& account, const std::uint64_t limit) noexcept
{
  return withConnection<std::vector<TransferData>>(source_,
                                                   [&](sqlpp::postgresql::connection& connection)
                                                   {
                                                     const db::ledger::LedgerTransfer transfers{};
                                                     return modelsFrom<TransferDataValidator>(
                                                       connection(sqlpp::select(sqlpp::all_of(transfers))
                                                                    .from(transfers)
                                                                    .where(transfers.fromAccountId == big(account) || transfers.toAccountId == big(account))
                                                                    .order_by(transfers.id.asc())
                                                                    .limit(limit)),
                                                       "ledger_transfer");
                                                   });
}

StorageResult<std::vector<AccountData>> PostgresStorage::accountsAfter(const std::optional<AccountId>& afterId, const std::uint64_t limit) noexcept
{
  return withConnection<std::vector<AccountData>>(
    source_,
    [&](sqlpp::postgresql::connection& connection)
    {
      const db::ledger::LedgerAccount accounts{};
      return modelsFrom<AccountDataValidator>(
        connection(sqlpp::select(sqlpp::all_of(accounts)).from(accounts).where(accounts.id > after(afterId)).order_by(accounts.id.asc()).limit(limit)),
        "ledger_account");
    });
}

StorageResult<std::vector<PostingData>> PostgresStorage::postingsOf(const AccountId& account, const std::optional<Seq>& afterSeq) noexcept
{
  return withConnection<std::vector<PostingData>>(source_,
                                                  [&](sqlpp::postgresql::connection& connection)
                                                  {
                                                    const db::ledger::LedgerPosting postings{};
                                                    return modelsFrom<PostingDataValidator>(
                                                      connection(sqlpp::select(sqlpp::all_of(postings))
                                                                   .from(postings)
                                                                   .where(postings.accountId == big(account) && postings.seq > after(afterSeq))
                                                                   .order_by(postings.seq.asc())),
                                                      "ledger_posting");
                                                  });
}

StorageResult<std::vector<JournalEntryData>> PostgresStorage::journalEntriesAfter(const std::optional<JournalEntryId>& afterId,
                                                                                  const std::uint64_t limit) noexcept
{
  return withConnection<std::vector<JournalEntryData>>(
    source_,
    [&](sqlpp::postgresql::connection& connection) -> StorageResult<std::vector<JournalEntryData>>
    {
      const db::ledger::LedgerJournalEntry journalEntries{};
      const auto headers = modelsFrom<JournalEntryHeaderDataValidator>(connection(sqlpp::select(sqlpp::all_of(journalEntries))
                                                                                    .from(journalEntries)
                                                                                    .where(journalEntries.id > after(afterId))
                                                                                    .order_by(journalEntries.id.asc())
                                                                                    .limit(limit)),
                                                                       "ledger_journal_entry");
      return headers.ok() ? withParts(connection, *headers.value) : StorageResult<std::vector<JournalEntryData>>::fail(failureOf(headers));
    });
}

StorageResult<std::vector<MoneyConfigSumData>> PostgresStorage::balanceSumsByMoneyConfig() noexcept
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

StorageResult<std::vector<MoneyConfigSumData>> PostgresStorage::balanceSumsOfType(const AccountType type) noexcept
{
  return withConnection<std::vector<MoneyConfigSumData>>(
    source_,
    [&](sqlpp::postgresql::connection& connection)
    {
      const db::ledger::LedgerAccount accounts{};
      return modelsFrom<MoneyConfigSumDataValidator>(connection(sqlpp::select(accounts.moneyTypeId, accounts.currencyId, sqlpp::sum(accounts.balance).as(sum))
                                                                  .from(accounts)
                                                                  .where(accounts.typeId == col(type))
                                                                  .group_by(accounts.moneyTypeId, accounts.currencyId)
                                                                  .order_by(accounts.moneyTypeId.asc(), accounts.currencyId.asc())),
                                                     "ledger_account (sum by money config)");
    });
}

StorageResult<std::optional<CheckpointData>> PostgresStorage::checkpoint(const AccountId& account) noexcept
{
  return withConnection<std::optional<CheckpointData>>(
    source_,
    [&](sqlpp::postgresql::connection& connection)
    {
      const db::ledger::LedgerReconciliationCheckpoint checkpoints{};
      return firstModel<CheckpointDataValidator>(
        connection(sqlpp::select(sqlpp::all_of(checkpoints)).from(checkpoints).where(checkpoints.accountId == big(account))),
        "ledger_reconciliation_checkpoint");
    });
}

StorageStatus PostgresStorage::saveCheckpoint(const CheckpointData& checkpoint) noexcept
{
  const std::int64_t account = big(checkpoint.account_id());
  const std::int64_t seq     = big(checkpoint.verified_seq());
  const Amount balance       = checkpoint.verified_balance().value();
  return withConnectionStatus(
    source_,
    [&](sqlpp::postgresql::connection& connection) -> StorageStatus
    {
      const db::ledger::LedgerReconciliationCheckpoint checkpoints{};
      connection(sqlpp::postgresql::insert_into(checkpoints)
                   .set(checkpoints.accountId = account, checkpoints.verifiedSeq = seq, checkpoints.verifiedBalance = balance)
                   .on_conflict(checkpoints.accountId)
                   .do_update(checkpoints.verifiedSeq = seq, checkpoints.verifiedBalance = balance, checkpoints.verifiedAt = std::chrono::system_clock::now()));
      return std::nullopt;
    });
}

StorageResult<std::vector<std::string>> PostgresStorage::verifyCatalog(const Catalog& catalog) noexcept
{
  return withConnection<std::vector<std::string>>(source_,
                                                  [&](sqlpp::postgresql::connection& connection)
                                                  {
                                                    std::vector<std::string> differences;
                                                    addDifferences(differences, "owner type", ownerTypeRows(catalog), storedOwnerTypeRows(connection));
                                                    addDifferences(differences, "ref type", refTypeRows(catalog), storedRefTypeRows(connection));
                                                    addDifferences(differences, "link type", linkTypeRows(catalog), storedLinkTypeRows(connection));
                                                    addDifferences(differences, "account type", accountTypeRows(catalog), storedAccountTypeRows(connection));
                                                    return StorageResult<std::vector<std::string>>::of(std::move(differences));
                                                  });
}

} // namespace ledger::pg
