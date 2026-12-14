#pragma once

#include <boxpp/types/detail/StrongNumberOperands.hpp>

namespace boxpp::detail
{

template<typename Root, typename Operand>
constexpr Root numberOf(const Operand& operand) noexcept
{
  if constexpr (isStrongNumber<Operand>)
  {
    return operand.value();
  }
  else
  {
    return static_cast<Root>(operand);
  }
}

} // namespace boxpp::detail
