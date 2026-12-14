#pragma once

#include "Account.hpp"
#include "AccountData.hpp"
#include "CheckpointData.hpp"
#include "JournalEntryData.hpp"
#include "JournalEntryLink.hpp"
#include "PostingData.hpp"
#include "TransferData.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <vector>

namespace ledger
{

// MemoryStorage's tables: the models themselves, by value, keyed by their strong ids (ids are 1, 2, …
// in insertion order; only a rollback removes one, the newest). A journal entry is kept whole, as the
// JournalEntryData it reads back as: its links, transfers and postings are written into it.
struct MemoryTables
{
  std::map<AccountId, AccountData> accounts;
  std::map<Account, AccountId> accountIds; // by what identifies the account
  std::map<JournalEntryId, JournalEntryData> journalEntries;
  std::map<IdempotencyKey, JournalEntryId> journalEntryByIdempotencyKey;
  std::map<JournalEntryId, JournalEntryId> reversalOf; // the reversed journal entry → the one reversing it
  std::map<JournalEntryLink, std::set<JournalEntryId>> journalEntriesByLink;
  std::map<TransferId, TransferData> transfers;
  std::map<AccountId, std::vector<PostingData>> postingsByAccount; // ascending seq
  std::map<AccountId, CheckpointData> checkpoints;
  std::uint32_t injectedFailures = 0; // the next lockAccounts calls that fail as Retryable
};

} // namespace ledger
