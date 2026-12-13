#pragma once

// The arithmetic of a number-based strong type (a type in spec/types whose chain ends at an
// integer or floating-point primitive, with no C++ representation on the way).
//
// A strong number has its root primitive's arithmetic, and every result is that primitive:
//
//   const std::int64_t left = balance - amount;          // Cents - PositiveCents
//   const auto [next, err]  = PositiveCents::create(left); // typed again only through create()
//   if (balance < amount) { ... }                         // comparisons give bool
//
// Each operand is one of:
//   - the strong type, or a strong type of its own line (itself and the types it derives from, or
//     the types that derive from it): a PositiveCents meets a Cents, never a NonZeroCents (a
//     sibling) and a UserId never an OrderId;
//   - a primitive number, taken as the root type: an integer for an integer root, any number for
//     a floating-point root (a float never goes silently into an integer).
//
// It computes exactly what the root type computes: the same promotion, the same overflow and the
// same division by zero. The no-crash rule (.claude/rules/cpp-code.md) applies as it does to the
// primitive: check untrusted values before adding, multiplying or dividing them.
// Only +, -, *, /, % (integer roots), unary + and -, and the six comparisons: nothing assigns,
// because a strong value never changes.

#include <cstdint>

#include <type_traits>

namespace boxpp
{

/// The base of every number-based strong type: brings these operators into reach.
struct StrongNumber
{
};

/// A strong number's line: itself, then its strong ancestors (`using lineage = TypeList<…>`).
template<typename... T>
struct TypeList
{
};

namespace detail
{

template<typename T>
inline constexpr bool isStrongNumber = std::is_base_of_v<StrongNumber, T>;

template<typename T, typename List>
struct ListHas;

template<typename T, typename... U>
struct ListHas<T, TypeList<U...>> : std::bool_constant<(std::is_same_v<T, U> || ...)>
{
};

/// Two strong numbers of one line: one is the other or derives from it.
template<typename A, typename B>
inline constexpr bool sameLine = ListHas<B, typename A::lineage>::value || ListHas<A, typename B::lineage>::value;

/// A primitive the strong number S takes as an operand.
template<typename S, typename P>
inline constexpr bool takesPrimitive =
  std::is_arithmetic_v<P> && !std::is_same_v<P, bool> && (std::is_floating_point_v<typename S::value_type> || std::is_integral_v<P>);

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

/// The operator's result: the root primitive.
template<typename A, typename B>
using RootOf = std::enable_if_t<Operands<A, B>::value, typename Operands<A, B>::Root>;

template<typename A, typename B>
using IntegerRootOf = std::enable_if_t<std::is_integral_v<RootOf<A, B>>, RootOf<A, B>>;

template<typename R, typename T>
constexpr R numberOf(const T& v) noexcept
{
  if constexpr (isStrongNumber<T>)
  {
    return v.value();
  }
  else
  {
    return static_cast<R>(v);
  }
}

} // namespace detail

template<typename A, typename B, typename R = detail::RootOf<A, B>>
constexpr R operator+(const A& a, const B& b) noexcept
{
  return static_cast<R>(detail::numberOf<R>(a) + detail::numberOf<R>(b));
}

template<typename A, typename B, typename R = detail::RootOf<A, B>>
constexpr R operator-(const A& a, const B& b) noexcept
{
  return static_cast<R>(detail::numberOf<R>(a) - detail::numberOf<R>(b));
}

template<typename A, typename B, typename R = detail::RootOf<A, B>>
constexpr R operator*(const A& a, const B& b) noexcept
{
  return static_cast<R>(detail::numberOf<R>(a) * detail::numberOf<R>(b));
}

template<typename A, typename B, typename R = detail::RootOf<A, B>>
constexpr R operator/(const A& a, const B& b) noexcept
{
  return static_cast<R>(detail::numberOf<R>(a) / detail::numberOf<R>(b));
}

template<typename A, typename B, typename R = detail::IntegerRootOf<A, B>>
constexpr R operator%(const A& a, const B& b) noexcept
{
  return static_cast<R>(detail::numberOf<R>(a) % detail::numberOf<R>(b));
}

template<typename A, typename R = std::enable_if_t<detail::isStrongNumber<A>, typename A::value_type>>
constexpr R operator+(const A& a) noexcept
{
  return a.value();
}

template<typename A, typename R = std::enable_if_t<detail::isStrongNumber<A>, typename A::value_type>>
constexpr R operator-(const A& a) noexcept
{
  return static_cast<R>(-a.value());
}

// Comparisons. A type compared with itself uses its own members (==, !=, <); these take the mixed
// pairs, and <=, >, >= for every pair.

template<typename A, typename B, typename R = detail::RootOf<A, B>>
constexpr bool operator==(const A& a, const B& b) noexcept
{
  return detail::numberOf<R>(a) == detail::numberOf<R>(b);
}

template<typename A, typename B, typename R = detail::RootOf<A, B>>
constexpr bool operator!=(const A& a, const B& b) noexcept
{
  return detail::numberOf<R>(a) != detail::numberOf<R>(b);
}

template<typename A, typename B, typename R = detail::RootOf<A, B>>
constexpr bool operator<(const A& a, const B& b) noexcept
{
  return detail::numberOf<R>(a) < detail::numberOf<R>(b);
}

template<typename A, typename B, typename R = detail::RootOf<A, B>>
constexpr bool operator<=(const A& a, const B& b) noexcept
{
  return detail::numberOf<R>(a) <= detail::numberOf<R>(b);
}

template<typename A, typename B, typename R = detail::RootOf<A, B>>
constexpr bool operator>(const A& a, const B& b) noexcept
{
  return detail::numberOf<R>(a) > detail::numberOf<R>(b);
}

template<typename A, typename B, typename R = detail::RootOf<A, B>>
constexpr bool operator>=(const A& a, const B& b) noexcept
{
  return detail::numberOf<R>(a) >= detail::numberOf<R>(b);
}

} // namespace boxpp
