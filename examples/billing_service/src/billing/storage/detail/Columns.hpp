#pragma once

#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/types/CentsOrZero.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/EnumConversions.hpp>
#include <boxpp/types/ValueResult.hpp>
#include <sqlpp11/sqlpp11.h>

#include <string_view>
#include <type_traits>

namespace billing::storage
{

// Values between the database and the models: enums are their numbers (catalog foreign keys) or,
// for the outboxes' status and call, their names; strong types their root value. A value read back
// that its type refuses is reported by the caller as Internal (the row breaks its model).

/// An integer enum as its column value.
template<typename Enum>
std::int64_t enumColumn(Enum value) noexcept;

/// An integer enum read from its column, or std::nullopt for a number the enum doesn't know.
template<typename Enum>
std::optional<Enum> enumFromColumn(std::int64_t value) noexcept;

/// A strong type made from its column value; std::nullopt when the type refuses it.
template<typename Strong, typename Raw>
std::optional<Strong> strongFromColumn(const Raw& value) noexcept;

/// Transaction types as their column values, in their order.
std::vector<std::int64_t> typeIds(const std::vector<billing_api::TransactionType>& types) noexcept;

/// A JSON array column (jsonb, read as text) of amounts, std::nullopt when it isn't an array of
/// non-negative integers.
std::optional<std::vector<billing_api::CentsOrZero>> centsArray(const std::string& text) noexcept;

/// Amounts as the JSON array text a jsonb column takes.
std::string centsArrayText(const std::vector<billing_api::CentsOrZero>& amounts) noexcept;

/// sqlpp11 reads a timestamp in microseconds; a model's time point may be finer.
std::chrono::time_point<std::chrono::system_clock, std::chrono::microseconds> microsecondsNow() noexcept;

/// An outbox's last_error: the error's first 8000 bytes, NULL for none.
sqlpp::value_or_null_t<sqlpp::text> errorColumn(const std::optional<std::string>& error) noexcept;

} // namespace billing::storage

#include "billing/storage/detail/Columns.tpp"
