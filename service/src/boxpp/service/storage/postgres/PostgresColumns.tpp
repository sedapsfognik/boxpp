#pragma once

#include <limits>

#include <boxpp/EnumConversions.hpp>
#include <boxpp/model/JsonArrayText.hpp>

#include <type_traits>

namespace boxpp
{

template<typename Strong>
std::int64_t bigintOf(const Strong& value) noexcept
{
  return bigintOf(std::uint64_t{value.value()});
}

template<typename Strong>
std::vector<std::int64_t> bigintsOf(const std::vector<Strong>& values) noexcept
{
  std::vector<std::int64_t> bigints;
  bigints.reserve(values.size());
  for (const Strong& value : values)
  {
    bigints.push_back(bigintOf(value));
  }

  return bigints;
}

template<typename Strong>
sqlpp::value_or_null_t<sqlpp::integer> bigintOrNull(const std::optional<Strong>& value)
{
  return value ? sqlpp::value_or_null(bigintOf(*value)) : sqlpp::value_or_null<sqlpp::integer>(sqlpp::null);
}

template<typename Strong>
std::int64_t exclusiveLowerBound(const std::optional<Strong>& value) noexcept
{
  return value ? bigintOf(*value) : std::int64_t{-1};
}

template<typename Enum>
std::int64_t enumColumn(const Enum value) noexcept
{
  return static_cast<std::int64_t>(static_cast<std::underlying_type_t<Enum>>(value));
}

template<typename Enum>
std::vector<std::int64_t> enumColumns(const std::vector<Enum>& values) noexcept
{
  std::vector<std::int64_t> columns;
  columns.reserve(values.size());
  for (const Enum value : values)
  {
    columns.push_back(enumColumn(value));
  }

  return columns;
}

template<typename Enum>
std::optional<Enum> enumFromColumn(const std::int64_t value) noexcept
{
  using Underlying = std::underlying_type_t<Enum>;
  if (value < static_cast<std::int64_t>(std::numeric_limits<Underlying>::min()) || value > static_cast<std::int64_t>(std::numeric_limits<Underlying>::max()))
  {
    return std::nullopt;
  }

  return fromInt<Enum>(static_cast<Underlying>(value));
}

template<typename Strong, typename Raw>
std::optional<Strong> strongFromColumn(const Raw& value) noexcept
{
  return Strong::create(value).value;
}

template<typename StrongText>
sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<StrongText>& text)
{
  return text ? sqlpp::value_or_null(std::string(text->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null);
}

template<typename Strong>
std::string jsonArrayColumn(const std::vector<Strong>& values) noexcept
{
  JsonArrayText array;
  for (const Strong& value : values)
  {
    array.add(value.value());
  }

  return array.str();
}

} // namespace boxpp
