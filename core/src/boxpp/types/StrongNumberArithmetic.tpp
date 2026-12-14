#pragma once

#include <boxpp/types/detail/NumberOf.hpp>

namespace boxpp
{

template<typename Left, typename Right, typename Root>
constexpr Root operator+(const Left& left, const Right& right) noexcept
{
  return static_cast<Root>(detail::numberOf<Root>(left) + detail::numberOf<Root>(right));
}

template<typename Left, typename Right, typename Root>
constexpr Root operator-(const Left& left, const Right& right) noexcept
{
  return static_cast<Root>(detail::numberOf<Root>(left) - detail::numberOf<Root>(right));
}

template<typename Left, typename Right, typename Root>
constexpr Root operator*(const Left& left, const Right& right) noexcept
{
  return static_cast<Root>(detail::numberOf<Root>(left) * detail::numberOf<Root>(right));
}

template<typename Left, typename Right, typename Root>
constexpr Root operator/(const Left& left, const Right& right) noexcept
{
  return static_cast<Root>(detail::numberOf<Root>(left) / detail::numberOf<Root>(right));
}

template<typename Left, typename Right, typename Root>
constexpr Root operator%(const Left& left, const Right& right) noexcept
{
  return static_cast<Root>(detail::numberOf<Root>(left) % detail::numberOf<Root>(right));
}

template<typename Operand, typename Root>
constexpr Root operator+(const Operand& operand) noexcept
{
  return operand.value();
}

template<typename Operand, typename Root>
constexpr Root operator-(const Operand& operand) noexcept
{
  return static_cast<Root>(-operand.value());
}

template<typename Left, typename Right, typename Root>
constexpr bool operator==(const Left& left, const Right& right) noexcept
{
  return detail::numberOf<Root>(left) == detail::numberOf<Root>(right);
}

template<typename Left, typename Right, typename Root>
constexpr bool operator!=(const Left& left, const Right& right) noexcept
{
  return detail::numberOf<Root>(left) != detail::numberOf<Root>(right);
}

template<typename Left, typename Right, typename Root>
constexpr bool operator<(const Left& left, const Right& right) noexcept
{
  return detail::numberOf<Root>(left) < detail::numberOf<Root>(right);
}

template<typename Left, typename Right, typename Root>
constexpr bool operator<=(const Left& left, const Right& right) noexcept
{
  return detail::numberOf<Root>(left) <= detail::numberOf<Root>(right);
}

template<typename Left, typename Right, typename Root>
constexpr bool operator>(const Left& left, const Right& right) noexcept
{
  return detail::numberOf<Root>(left) > detail::numberOf<Root>(right);
}

template<typename Left, typename Right, typename Root>
constexpr bool operator>=(const Left& left, const Right& right) noexcept
{
  return detail::numberOf<Root>(left) >= detail::numberOf<Root>(right);
}

} // namespace boxpp
