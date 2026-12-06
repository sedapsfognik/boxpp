#pragma once

// In-memory storage: the fast implementation for unit tests, and the oracle the MySQL storage is
// compared against in property tests. Transactions are serialized by one mutex (a transaction
// holds it from begin to commit/rollback), with an undo log for rollback.

#include "ledger/engine/storage.h"

#include <map>
#include <memory>
#include <mutex>

namespace ledger
{

class MemoryStorage final : public Storage, public std::enable_shared_from_this<MemoryStorage>
{
public:
  MemoryStorage();
  ~MemoryStorage() override;

  std::unique_ptr<StorageTx> begin() override;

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

  // Test hooks.
  void tamperBalance(AccountId id, Amount balance); // bypasses the engine (for reconciliation tests)
  void injectRetryableFailures(int count);          // next `count` lockAccounts calls throw RetryableError

  struct Data;

private:
  friend class MemoryTx;
  std::recursive_mutex mutex_;
  std::unique_ptr<Data> data_;
};

} // namespace ledger
