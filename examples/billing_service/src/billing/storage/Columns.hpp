#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/EnumConversions.hpp>
#include <boxpp/types/ValueResult.hpp>

#include <string_view>
#include <type_traits>

namespace billing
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

} // namespace billing

#include "billing/storage/Columns.tpp"
