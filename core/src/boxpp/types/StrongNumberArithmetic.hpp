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
//
// Each operator takes any Left and Right and is a candidate only for the pairs above
// (detail::RootOf, StrongNumberOperands.hpp); Root is the root primitive it computes in.

#include <boxpp/types/detail/StrongNumberOperands.hpp>

namespace boxpp
{

template<typename Left, typename Right, typename Root = detail::RootOf<Left, Right>>
constexpr Root operator+(const Left& left, const Right& right) noexcept;

template<typename Left, typename Right, typename Root = detail::RootOf<Left, Right>>
constexpr Root operator-(const Left& left, const Right& right) noexcept;

template<typename Left, typename Right, typename Root = detail::RootOf<Left, Right>>
constexpr Root operator*(const Left& left, const Right& right) noexcept;

template<typename Left, typename Right, typename Root = detail::RootOf<Left, Right>>
constexpr Root operator/(const Left& left, const Right& right) noexcept;

template<typename Left, typename Right, typename Root = detail::IntegerRootOf<Left, Right>>
constexpr Root operator%(const Left& left, const Right& right) noexcept;

template<typename Operand, typename Root = detail::StrongRootOf<Operand>>
constexpr Root operator+(const Operand& operand) noexcept;

template<typename Operand, typename Root = detail::StrongRootOf<Operand>>
constexpr Root operator-(const Operand& operand) noexcept;

// Comparisons. A type compared with itself uses its own members (==, !=, <); these take the mixed
// pairs, and <=, >, >= for every pair.

template<typename Left, typename Right, typename Root = detail::RootOf<Left, Right>>
constexpr bool operator==(const Left& left, const Right& right) noexcept;

template<typename Left, typename Right, typename Root = detail::RootOf<Left, Right>>
constexpr bool operator!=(const Left& left, const Right& right) noexcept;

template<typename Left, typename Right, typename Root = detail::RootOf<Left, Right>>
constexpr bool operator<(const Left& left, const Right& right) noexcept;

template<typename Left, typename Right, typename Root = detail::RootOf<Left, Right>>
constexpr bool operator<=(const Left& left, const Right& right) noexcept;

template<typename Left, typename Right, typename Root = detail::RootOf<Left, Right>>
constexpr bool operator>(const Left& left, const Right& right) noexcept;

template<typename Left, typename Right, typename Root = detail::RootOf<Left, Right>>
constexpr bool operator>=(const Left& left, const Right& right) noexcept;

} // namespace boxpp

#include "StrongNumberArithmetic.tpp"
