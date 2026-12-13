#pragma once

// PostgreSQL implementation of the storage port, on sqlpp11. The tables are the ones the service's
// migrations create (db/ledger/migrations); their sqlpp11 classes are generated at build time from
// the committed snapshot, db/ledger/schema.sql (`boxpp sql-tables`), so a query that names a column
// the schema doesn't have fails to compile. A column has its model field's name, so every read is
// boxpp's row reader (PostgresSqlppRowReader) into the storage model, with no row struct between; a
// row its model refuses is a Corrupt failure. Writes are sqlpp11 statements fed from the models.
//
// Connections come from the caller: in the service, boxpp's pool for the `ledger` database
// (LedgerService::ledgerPostgres()); in tests, a small pool of their own.

#include "ledger/core/Catalog.hpp"
#include "ledger/engine/Storage.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <sqlpp11/postgresql/connection.h>

namespace ledger::pg
{

// A borrowed connection: `conn` stays valid while `hold` (the pool's guard) lives.
struct Lease
{
  sqlpp::postgresql::connection* conn = nullptr;
  std::shared_ptr<void> hold;
};

using ConnectionSource = std::function<Lease()>;

class PostgresStorage final : public Storage
{
public:
  // `source` lends a connection, or a Lease without one when it has none (a Failed result). It may
  // connect through sqlpp11, which throws (the tests' pool): the storage calls it inside the
  // boundary that turns sqlpp11's exceptions into failures, so nothing escapes.
  explicit PostgresStorage(ConnectionSource source) noexcept;

  // A transaction on a borrowed connection, owned by the ledger.
  StorageResult<std::unique_ptr<StorageTx>> begin() noexcept override;
  // Joins a transaction the caller already started on its own connection (same database). The
  // returned object never commits or rolls back.
  static std::unique_ptr<StorageTx> join(sqlpp::postgresql::connection& callerConnection) noexcept;

  StorageResult<std::optional<AccountData>> findAccount(const Account& account) noexcept override;
  StorageResult<std::optional<AccountData>> account(const AccountId& id) noexcept override;
  StorageResult<std::vector<AccountData>> accountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept override;
  StorageResult<std::optional<JournalEntryData>> journalEntry(const JournalEntryId& id) noexcept override;
  StorageResult<std::vector<JournalEntryId>> journalEntriesByLink(const JournalEntryLink& link) noexcept override;
  StorageResult<std::vector<TransferData>> transfersOf(const AccountId& account, std::uint64_t limit) noexcept override;
  StorageResult<std::optional<JournalEntryId>> latestJournalEntryOf(const std::vector<AccountId>& accounts, JournalTemplate templ) noexcept override;
  StorageResult<std::vector<AccountData>> accountsAfter(const std::optional<AccountId>& after, std::uint64_t limit) noexcept override;
  StorageResult<std::vector<PostingData>> postingsOf(const AccountId& account, const std::optional<Seq>& afterSeq) noexcept override;
  StorageResult<std::vector<JournalEntryData>> journalEntriesAfter(const std::optional<JournalEntryId>& after, std::uint64_t limit) noexcept override;
  StorageResult<std::vector<MoneyConfigSumData>> balanceSumsByMoneyConfig() noexcept override;
  StorageResult<std::vector<MoneyConfigSumData>> balanceSumsOfType(AccountType type) noexcept override;
  StorageResult<std::optional<CheckpointData>> checkpoint(const AccountId& account) noexcept override;
  StorageStatus saveCheckpoint(const CheckpointData& checkpoint) noexcept override;

  // Compares the seeded catalog tables with the C++ catalog. Returns the differences (empty = in
  // sync). Call at startup and refuse to post if they differ (Appendix B, B1).
  StorageResult<std::vector<std::string>> verifyCatalog(const Catalog& catalog) noexcept;

private:
  ConnectionSource source_;
};

// Runs a statement outside the typed API (DDL, savepoints, tests).
StorageStatus execute(sqlpp::postgresql::connection& conn, const std::string& sql) noexcept;

// Runs the `-- migrate:up` part of a dbmate migration. For tests and local tooling; the service's
// databases are migrated by dbmate.
StorageStatus applyMigrationFile(sqlpp::postgresql::connection& conn, const std::string& path) noexcept;

} // namespace ledger::pg
