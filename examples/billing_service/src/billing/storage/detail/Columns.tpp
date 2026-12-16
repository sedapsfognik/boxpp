#pragma once

#include <limits>

namespace billing::storage
{

template<typename Enum>
std::int64_t enumColumn(Enum value) noexcept
{
  return static_cast<std::int64_t>(static_cast<std::underlying_type_t<Enum>>(value));
}

template<typename Enum>
std::optional<Enum> enumFromColumn(std::int64_t value) noexcept
{
  using Underlying = std::underlying_type_t<Enum>;
  if (value < static_cast<std::int64_t>(std::numeric_limits<Underlying>::min()) || value > static_cast<std::int64_t>(std::numeric_limits<Underlying>::max()))
  {
    return std::nullopt;
  }

  return boxpp::fromInt<Enum>(static_cast<Underlying>(value));
}

template<typename Strong, typename Raw>
std::optional<Strong> strongFromColumn(const Raw& value) noexcept
{
  return Strong::create(value).value;
}

} // namespace billing::storage
