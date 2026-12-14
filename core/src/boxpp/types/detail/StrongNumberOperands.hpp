#pragma once

#include <boxpp/types/StrongNumber.hpp>
#include <boxpp/types/TypeList.hpp>

#include <type_traits>

// Which pairs of operands the strong-number operators (StrongNumberArithmetic.hpp) take, and
// what they compute in. The operators are templates over any two operand types and must
// step aside for every other pair (C++17 has no `requires`): RootOf<A, B> names a type
// only for a pair they take, so for any other pair the operator is not a candidate.
namespace boxpp::detail
{

template<typename T>
inline constexpr bool isStrongNumber = std::is_base_of_v<StrongNumber, T>;

/// Whether T is one of the types of `Line` (a TypeList).
template<typename T, typename Line>
struct IsInLine;

template<typename T, typename... LineTypes>
struct IsInLine<T, TypeList<LineTypes...>> : std::bool_constant<(std::is_same_v<T, LineTypes> || ...)>
{
};

/// Two strong numbers of one line: one is the other or derives from it.
template<typename A, typename B>
inline constexpr bool sameLine = IsInLine<B, typename A::lineage>::value || IsInLine<A, typename B::lineage>::value;

/// A primitive the strong number S takes as an operand: any number for a floating-point root,
/// an integer for an integer root (a float never goes silently into an integer); never bool.
template<typename S, typename P>
inline constexpr bool takesPrimitive =
  std::is_arithmetic_v<P> && !std::is_same_v<P, bool> && (std::is_floating_point_v<typename S::value_type> || std::is_integral_v<P>);

/// Whether A and B are operands of one operator, and its root primitive (Root) when they are:
/// two strong numbers of one line, or a strong number and a primitive it takes.
template<typename A, typename B, bool StrongA = isStrongNumber<A>, bool StrongB = isStrongNumber<B>>
struct Operands : std::false_type
{
};

template<typename A, typename B>
struct Operands<A, B, true, true> : std::bool_constant<sameLine<A, B>>
{
  using Root = typename A::value_type;
};

template<typename A, typename B>
struct Operands<A, B, true, false> : std::bool_constant<takesPrimitive<A, B>>
{
  using Root = typename A::value_type;
};

template<typename A, typename B>
struct Operands<A, B, false, true> : std::bool_constant<takesPrimitive<B, A>>
{
  using Root = typename B::value_type;
};

/// The operator's result, the root primitive; no type at all for a pair it doesn't take.
template<typename A, typename B>
using RootOf = std::enable_if_t<Operands<A, B>::value, typename Operands<A, B>::Root>;

/// The same, for the operators only an integer root has (%).
template<typename A, typename B>
using IntegerRootOf = std::enable_if_t<std::is_integral_v<RootOf<A, B>>, RootOf<A, B>>;

/// The result of a unary operator (+, -): a strong number's root primitive.
template<typename Operand>
using StrongRootOf = std::enable_if_t<isStrongNumber<Operand>, typename Operand::value_type>;

} // namespace boxpp::detail
