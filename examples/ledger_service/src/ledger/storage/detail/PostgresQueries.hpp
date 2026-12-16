#pragma once

// The queries a transaction (PostgresTx) and the committed-data reads (PostgresStorage) both run.
// They throw what sqlpp11 throws: call them only inside guarded().

#include "Account.hpp"
#include "AccountData.hpp"
#include "JournalEntryData.hpp"
#include "JournalEntryHeaderData.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <optional>
#include <vector>

#include <boxpp/service/storage/StorageResult.hpp>
#include <sqlpp11/postgresql/connection.h>

namespace ledger::pg
{

// The account with this id, if there is one.
boxpp::StorageResult<std::optional<AccountData>> accountWhereId(sqlpp::postgresql::connection& connection, const AccountId& id);

// The account with what identifies it (type, owner, money config, ref), if there is one.
boxpp::StorageResult<std::optional<AccountData>> accountWhereIdentity(sqlpp::postgresql::connection& connection, const Account& account);

// The id of this account, created (open, balance 0) when there is none. A concurrent first posting
// may create the same account: whoever loses the race reads the winner's row (ON CONFLICT waits for
// the winner's commit).
boxpp::StorageResult<AccountId> accountIdCreatingIt(sqlpp::postgresql::connection& connection, const Account& account);

// The journal entries (headers in ascending id order) with what each posted: their links, transfers
// and postings, each read into its model.
boxpp::StorageResult<std::vector<JournalEntryData>> withParts(sqlpp::postgresql::connection& connection, const std::vector<JournalEntryHeaderData>& headers);

// The journal entry with this id, with its parts, if there is one.
boxpp::StorageResult<std::optional<JournalEntryData>> journalEntryWhereId(sqlpp::postgresql::connection& connection, const JournalEntryId& id);

} // namespace ledger::pg
