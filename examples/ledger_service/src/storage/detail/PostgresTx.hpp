#pragma once

#include "generated/cpp/types/DbLockTimeout.hpp"
#include "storage/engine/StorageTx.hpp"

#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/storage/postgres/PostgresConnectionGuard.hpp>
#include <sqlpp11/postgresql/connection.h>

namespace ledger::pg
{

// A PostgreSQL transaction: one the ledger owns, on a borrowed connection (PostgresStorage::begin),
// or the caller's own, joined (PostgresStorage::join), which it never commits or rolls back. An owned
// transaction commits with writeJournalEntry (the posting's last statement; commit() then only
// confirms it) and is rolled back when it is destroyed still open.
class PostgresTx final : public StorageTx
{
public:
  // Owned: the connection `guard` lends, given back to its pool when the transaction goes. BEGIN goes
  // with the first statement (one round trip) with SET LOCAL lock_timeout = `dbLockTimeout`, and COMMIT
  // with the journal entry's write.
  PostgresTx(boxpp::PostgresConnectionGuard guard, const ledger_api::DbLockTimeout& dbLockTimeout) noexcept;
  // Joined: the caller's connection and transaction.
  explicit PostgresTx(sqlpp::postgresql::connection& connection) noexcept;
  ~PostgresTx() noexcept override;

  boxpp::StorageResult<AccountId> resolveAccount(const Account& account) noexcept override;
  boxpp::StorageResult<std::vector<AccountData>> resolveAndLockAccounts(const std::vector<Account>& accounts) noexcept override;
  boxpp::StorageResult<std::vector<AccountData>> lockAccounts(const std::vector<AccountId>& sortedIds) noexcept override;
  boxpp::StorageResult<std::optional<JournalEntryHeaderData>> findByIdempotencyKey(const IdempotencyKey& key) noexcept override;
  // The lock statement and the key's lookup in one round trip.
  boxpp::StorageResult<LockedAccountsData> lockAccountsAndFindPosted(const std::vector<Account>& accounts, const IdempotencyKey& key) noexcept override;
  boxpp::StorageResult<std::optional<JournalEntryId>> findReversalOf(const JournalEntryId& id) noexcept override;
  boxpp::StorageResult<std::vector<JournalEntryId>> journalEntriesWithLink(const JournalEntryLink& link) noexcept override;
  boxpp::StorageResult<WrittenJournalEntryData> writeJournalEntry(const JournalEntryWriteData& write) noexcept override;
  boxpp::StorageResult<void> closeAccount(const AccountId& id) noexcept override;
  boxpp::StorageResult<std::optional<JournalEntryData>> loadJournalEntry(const JournalEntryId& id) noexcept override;
  boxpp::StorageResult<std::optional<AccountData>> loadAccount(const AccountId& id) noexcept override;
  boxpp::StorageResult<void> commit() noexcept override;
  boxpp::StorageResult<void> rollback() noexcept override;

private:
  // BEGIN, for a statement that can't carry it in its round trip; nothing once it ran.
  boxpp::StorageResult<void> beginIfNeeded() noexcept;

  sqlpp::postgresql::connection& connection_;           // initialised before guard_ takes the guard
  std::optional<boxpp::PostgresConnectionGuard> guard_; // the borrowed connection; none when joined
  // BEGIN and the lock timeout: what an owned transaction runs first (none for a joined one).
  std::vector<std::string> beginStatements_;
  bool owned_;
  bool begun_     = false; // BEGIN was sent
  bool committed_ = false; // COMMIT went with the write and succeeded
  bool done_      = false;
};

} // namespace ledger::pg
