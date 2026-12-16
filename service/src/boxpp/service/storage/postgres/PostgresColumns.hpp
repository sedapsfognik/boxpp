#pragma once

// Values → columns (and back, for a hand-written row reader): how a storage writes the models' strong
// types and enums into PostgreSQL columns. An enum is its number (a catalog foreign key), a strong type
// its root value, an optional a nullable column. Reading a whole row into its model is the generic
// readers' (PostgresRows.hpp).

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <sqlpp11/sqlpp11.h>

namespace boxpp
{

/// A u64 (a row id, a seq) as the BIGINT column holds it. A value past BIGINT's range can't be a
/// stored one: it becomes BIGINT's largest, which no row reaches.
std::int64_t bigintOf(std::uint64_t value) noexcept;

/// A strong unsigned number (a row id, an owner id) as its BIGINT column.
template<typename Strong>
std::int64_t bigintOf(const Strong& value) noexcept;

/// Strong numbers as BIGINTs, for an IN list.
template<typename Strong>
std::vector<std::int64_t> bigintsOf(const std::vector<Strong>& values) noexcept;

/// An optional strong number as a nullable BIGINT column.
template<typename Strong>
sqlpp::value_or_null_t<sqlpp::integer> bigintOrNull(const std::optional<Strong>& value);

/// The exclusive lower bound of a scan: the given row id or seq, or below every one (-1) when absent.
template<typename Strong>
std::int64_t exclusiveLowerBound(const std::optional<Strong>& value) noexcept;

/// An integer enum as its column value.
template<typename Enum>
std::int64_t enumColumn(Enum value) noexcept;

/// Integer enums as their column values, in their order, for an IN list.
template<typename Enum>
std::vector<std::int64_t> enumColumns(const std::vector<Enum>& values) noexcept;

/// An integer enum read from its column, or std::nullopt for a number the enum doesn't know.
template<typename Enum>
std::optional<Enum> enumFromColumn(std::int64_t value) noexcept;

/// A strong type made from its column value; std::nullopt when the type refuses it.
template<typename Strong, typename Raw>
std::optional<Strong> strongFromColumn(const Raw& value) noexcept;

/// An optional text as a nullable column.
sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<std::string>& text);

/// An optional strong text (an idempotency key, an actor) as a nullable column, by its value.
template<typename StrongText>
sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<StrongText>& text);

/// Strong numbers as the JSON array text a jsonb column takes ("[100,500]").
template<typename Strong>
std::string jsonArrayColumn(const std::vector<Strong>& values) noexcept;

/// Now, as precise as a timestamp column keeps it: sqlpp11 reads a timestamp in microseconds, a model's
/// time point may be finer.
std::chrono::time_point<std::chrono::system_clock, std::chrono::microseconds> microsecondsNow() noexcept;

} // namespace boxpp

#include <boxpp/service/storage/postgres/PostgresColumns.tpp>
