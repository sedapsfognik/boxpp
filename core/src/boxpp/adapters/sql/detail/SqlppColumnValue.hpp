#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/adapters/sql/SqlppRowWriterBase.hpp>

// A field a SqlppRowWriterBase collected, as the value of the column it is written to.
//
// One overload per C++ type a sqlpp11 column has (integral → int64_t, unsigned → uint64_t,
// floating point → double, text → std::string, boolean → bool, a date or time →
// std::chrono::time_point). Each sets `value` to the field converted to that type and
// returns false only when the field is text that isn't the column's number. `value` stays
// empty when the column takes nothing from the field: a time column from anything but the
// model's `timestamp` milliseconds, or a column type no model field has (a blob).
namespace boxpp::detail
{

bool columnValue(const SqlppRowWriterBase::FieldValue& field, std::optional<int64_t>& value) noexcept;
bool columnValue(const SqlppRowWriterBase::FieldValue& field, std::optional<uint64_t>& value) noexcept;
bool columnValue(const SqlppRowWriterBase::FieldValue& field, std::optional<double>& value) noexcept;
bool columnValue(const SqlppRowWriterBase::FieldValue& field, std::optional<std::string>& value) noexcept;
bool columnValue(const SqlppRowWriterBase::FieldValue& field, std::optional<bool>& value) noexcept;

/// Any date or time column (sqlpp11's microsecond_point, day_point…) from the model's
/// `timestamp`, milliseconds since the Unix epoch.
template<typename Clock, typename Duration>
bool columnValue(const SqlppRowWriterBase::FieldValue& field, std::optional<std::chrono::time_point<Clock, Duration>>& value) noexcept;

/// A column type no model field has (a blob, a time of day): nothing to write.
template<typename Other>
bool columnValue(const SqlppRowWriterBase::FieldValue& field, std::optional<Other>& value) noexcept;

} // namespace boxpp::detail

#include "SqlppColumnValue.tpp"
