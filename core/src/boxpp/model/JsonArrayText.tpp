#pragma once

#include <type_traits>

namespace boxpp
{

template<typename T>
void JsonArrayText::add(const T& value) noexcept
{
  // T is whatever a generated array field holds: a generated enum, any fixed-width integer,
  // float or double, bool, a string.
  if constexpr (std::is_same_v<T, bool>)
  {
    addBool(value);
  }
  else if constexpr (std::is_enum_v<T>)
  {
    add(static_cast<std::underlying_type_t<T>>(value));
  }
  else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>)
  {
    addSigned(static_cast<std::int64_t>(value));
  }
  else if constexpr (std::is_integral_v<T>)
  {
    addUnsigned(static_cast<std::uint64_t>(value));
  }
  else if constexpr (std::is_floating_point_v<T>)
  {
    addDouble(static_cast<double>(value));
  }
  else
  {
    static_assert(std::is_constructible_v<std::string, const T&>, "JsonArrayText::add takes a number, a bool, an enum or a string");
    addString(std::string(value));
  }
}

} // namespace boxpp
