#pragma once

// Reading MemoryTables' rows, for MemoryStorage and its transactions.

#include "JournalEntryLink.hpp"
#include "generated/cpp/boxpp/StorageFailure.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <boxpp/service/storage/StorageResult.hpp>

namespace ledger
{

// The failure of a read or write that names a row the tables don't have.
boxpp::StorageFailure missingRow(const std::string& what, std::uint64_t id) noexcept;

// The id the next row of a table gets: one more than its count (only the newest row is ever removed).
template<class Id, class Row>
Id nextIdOf(const std::map<Id, Row>& table) noexcept;

// A copy of the row with this id, if there is one.
template<class Id, class Row>
boxpp::StorageResult<std::optional<Row>> copyOf(const std::map<Id, Row>& table, const Id& id) noexcept;

// Up to `limit` rows after `after` (exclusive; absent: from the first), in id order.
template<class Id, class Row>
std::vector<Row> rowsAfter(const std::map<Id, Row>& table, const std::optional<Id>& after, std::uint64_t limit) noexcept;

// The ids of the journal entries carrying a link, ascending.
std::vector<JournalEntryId> linkedTo(const std::map<JournalEntryLink, std::set<JournalEntryId>>& index, const JournalEntryLink& link) noexcept;

} // namespace ledger
