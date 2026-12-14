#pragma once

#include "generated/cpp/models/core/Failure.hpp"

#include <optional>

namespace billing
{

/// A value an operation may refuse to give: `value` when ok(), `failure` otherwise. A provider, a
/// flow or the storage returns one; the handler turns its Failure into the endpoint's status
/// (billing/core/FailureAnswer). For an operation with no value, a std::optional<Failure> is the
/// outcome: empty is done.
template<class T>
struct Outcome
{
  bool ok() const noexcept;

  static Outcome of(T value) noexcept;
  static Outcome fail(Failure failure) noexcept;

  std::optional<T> value         = std::nullopt;
  std::optional<Failure> failure = std::nullopt;
};

} // namespace billing

#include "billing/core/Outcome.tpp"
