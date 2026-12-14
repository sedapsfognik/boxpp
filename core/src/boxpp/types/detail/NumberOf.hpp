#pragma once

namespace boxpp::detail
{

/// An operand of a strong-number operator as the root primitive Root: a strong number's
/// value(), a primitive converted.
template<typename Root, typename Operand>
constexpr Root numberOf(const Operand& operand) noexcept;

} // namespace boxpp::detail

#include "NumberOf.tpp"
