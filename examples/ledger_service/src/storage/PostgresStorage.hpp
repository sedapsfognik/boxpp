#pragma once

// PostgreSQL implementation of the storage port, on sqlpp11. The tables are the ones the service's
// migrations create (db/ledger/migrations); their sqlpp11 classes are generated at build time from
// the committed snapshot, db/ledger/schema.sql (`boxpp sql-tables`), so a query that names a column
// the schema doesn't have fails to compile. A column has its model field's name, so every read is
// boxpp's row reader (PostgresSqlppRowReader) into the storage model, with no row struct between; a
// row its model refuses is a Corrupt failure. Writes are sqlpp11 statements fed from the models.
//
// Connections come from the caller: in the service, boxpp's pool for the `ledger` database
// (LedgerService::getLedgerPostgres()); in tests, a small pool of their own.

#include "generated/cpp/types/DbLockTimeout.hpp"
#include "logic/core/Catalog.hpp"
#include "storage/engine/Storage.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/storage/postgres/PostgresConnectionGuard.hpp>
#include <sqlpp11/postgresql/connection.h>

namespace ledger::pg
{

class PostgresStorage final : public Storage
{
public:
  // Its connections come from `lend` (a pool's: none when it isn't connected, an Unavailable result). `lend`
  // may connect through sqlpp11, which throws (the tests' pool): boxpp::lentConnection calls it inside
  // the boundary that turns sqlpp11's exceptions into failures, so nothing escapes.
  // `dbLockTimeout`: how long a transaction it begins waits for a row lock (LedgerSettings).
  PostgresStorage(boxpp::PostgresConnectionGuard::Lender lend, ledger_api::DbLockTimeout dbLockTimeout) noexcept;

  // A transaction on a borrowed connection, owned by the ledger.
  boxpp::StorageResult<std::unique_ptr<StorageTx>> begin() noexcept override;
  // Joins a transaction the caller already started on its own connection (same database). The
  // returned object never commits or rolls back.
  static std::unique_ptr<StorageTx> join(sqlpp::postgresql::connection& callerConnection) noexcept;

  boxpp::StorageResult<std::optional<AccountData>> getAccount(const Account& account) noexcept override;
  boxpp::StorageResult<std::optional<AccountData>> getAccount(const AccountId& id) noexcept override;
  boxpp::StorageResult<std::vector<AccountData>> getAccountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept override;
  boxpp::StorageResult<std::optional<JournalEntryData>> getJournalEntry(const JournalEntryId& id) noexcept override;
  boxpp::StorageResult<std::vector<JournalEntryId>> getJournalEntriesByLink(const JournalEntryLink& link) noexcept override;
  boxpp::StorageResult<std::vector<TransferData>> getTransfers(const AccountId& account, std::uint64_t limit) noexcept override;
  boxpp::StorageResult<std::optional<JournalEntryId>> getLatestJournalEntry(const std::vector<AccountId>& accounts,
                                                                            LedgerOperation ledgerOperation) noexcept override;
  boxpp::StorageResult<std::vector<AccountData>> getAccountsAfter(const std::optional<AccountId>& after, std::uint64_t limit) noexcept override;
  boxpp::StorageResult<std::vector<JournalEntryData>> getJournalEntriesAfter(const std::optional<JournalEntryId>& after, std::uint64_t limit) noexcept override;
  boxpp::StorageResult<std::vector<MoneyConfigSumData>> getBalanceSumsByMoneyConfig() noexcept override;
  boxpp::StorageResult<std::vector<MoneyConfigSumData>> getBalanceSumsOfType(AccountType type) noexcept override;
  boxpp::StorageResult<std::vector<CheckpointData>> getCheckpoints(const std::vector<AccountId>& accounts) noexcept override;
  boxpp::StorageResult<std::vector<PostingData>> getPostingsSinceCheckpoints(const std::vector<AccountId>& accounts) noexcept override;
  boxpp::StorageResult<void> saveCheckpoints(const std::vector<CheckpointData>& checkpoints) noexcept override;
  // Compares the seeded catalog tables with the C++ catalog (Appendix B, B1).
  boxpp::StorageResult<std::vector<std::string>> verifyCatalog(const Catalog& catalog) noexcept override;

private:
  boxpp::PostgresConnectionGuard::Lender lend_;
  ledger_api::DbLockTimeout dbLockTimeout_;
};

} // namespace ledger::pg
