#pragma once

// PostgreSQL implementation of the storage port, on sqlpp11. The tables are the ones the service's
// migrations create (db/ledger/migrations); their sqlpp11 classes are generated at build time from
// the committed snapshot, db/ledger/schema.sql (`boxpp sql-tables`), so a query that names a column
// the schema doesn't have fails to compile.
//
// Connections come from the caller: in the service, boxpp's pool for the `ledger` database
// (LedgerService::ledgerPostgres()); in tests, a small pool of their own.

#include "ledger/core/catalog.h"
#include "ledger/engine/storage.h"

#include <sqlpp11/postgresql/connection.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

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
  explicit PostgresStorage(ConnectionSource source);

  // A transaction on a borrowed connection, owned by the ledger.
  std::unique_ptr<StorageTx> begin() override;
  // Joins a transaction the caller already started on its own connection (same database). The
  // returned object never commits or rolls back.
  static std::unique_ptr<StorageTx> join(sqlpp::postgresql::connection& callerConnection);

  std::optional<AccountRecord> findAccount(const AccountKey& key) override;
  std::optional<AccountRecord> account(AccountId id) override;
  std::vector<AccountRecord> accountsOfOwner(OwnerId owner, const std::vector<AccountTypeId>& types) override;
  std::optional<JournalEntryRecord> entry(JournalEntryId id) override;
  std::vector<JournalEntryId> entriesByLink(const Link& link) override;
  std::vector<TransferRecord> transfersOf(AccountId account, std::size_t limit) override;
  std::optional<JournalEntryId> latestEntryOf(const std::vector<AccountId>& accounts, TemplateId templ) override;
  std::vector<AccountRecord> accountsAfter(AccountId afterId, std::size_t limit) override;
  std::vector<PostingRecord> postingsOf(AccountId account, Seq afterSeq) override;
  std::vector<JournalEntryRecord> entriesAfter(JournalEntryId afterId, std::size_t limit) override;
  std::vector<UnitSum> balanceSumsByUnit() override;
  std::vector<UnitSum> balanceSumsOfType(AccountTypeId type) override;
  std::optional<Checkpoint> checkpoint(AccountId account) override;
  void saveCheckpoint(AccountId account, Checkpoint cp) override;

  // Compares the seeded catalog tables with the C++ catalog. Returns the differences (empty = in
  // sync). Call at startup and refuse to post if they differ (Appendix B, B1).
  std::vector<std::string> verifyCatalog(const Catalog& catalog);

private:
  ConnectionSource source_;
};

// Runs a statement outside the typed API (DDL, savepoints, tests). Database errors become the
// ledger's StorageError family, as in the storage itself.
void execute(sqlpp::postgresql::connection& conn, const std::string& sql);

// Runs the `-- migrate:up` part of a dbmate migration. For tests and local tooling; the service's
// databases are migrated by dbmate.
void applyMigrationFile(sqlpp::postgresql::connection& conn, const std::string& path);

} // namespace ledger::pg
