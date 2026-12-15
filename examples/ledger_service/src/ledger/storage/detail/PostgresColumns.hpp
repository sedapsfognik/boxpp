#pragma once

// Values → columns: how the storage writes the models' strong types and enums into the PostgreSQL
// columns (db/ledger/schema.sql).

#include "ledger/core/ProtocolTypes.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <sqlpp11/sqlpp11.h>

namespace ledger::pg
{

// A u64 (a row id, a seq) as the BIGINT column holds it. A value past BIGINT's range can't be a
// stored one: it becomes BIGINT's largest, which no row reaches.
std::int64_t asBigint(std::uint64_t value) noexcept;

// A strong u64 (AccountId, JournalEntryId, TransferId, OwnerId, Seq) as its BIGINT column.
template<class StrongNumber>
std::int64_t asBigint(const StrongNumber& value) noexcept;

// Account ids as BIGINTs, for an IN list.
std::vector<std::int64_t> asBigints(const std::vector<AccountId>& ids) noexcept;

// The exclusive lower bound of a scan: the given row id or seq, or below every one (-1) when absent.
template<class StrongNumber>
std::int64_t exclusiveLowerBound(const std::optional<StrongNumber>& value) noexcept;

// An enum as the integer column stores it (AccountStatus, AccountType, LinkType, …).
template<class Enum>
std::int64_t enumAsBigint(Enum value) noexcept;

// An optional text field as a nullable column: a plain string (the metadata JSON) as it is, a
// model's strong string (an idempotency key, an actor) by its value.
sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<std::string>& text);
template<class StrongText>
sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<StrongText>& text);

// An optional journal entry id as a nullable BIGINT column.
sqlpp::value_or_null_t<sqlpp::integer> idOrNull(const std::optional<JournalEntryId>& id);

} // namespace ledger::pg
