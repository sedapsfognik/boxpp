#pragma once

#include <optional>
#include <string>

namespace ledger
{

// A value that an operation or the catalog may refuse to build: `value` when ok(), `error` otherwise.
template<class T>
struct Result
{
  bool ok() const noexcept;

  static Result of(T value) noexcept;
  static Result fail(std::string error) noexcept;

  std::optional<T> value = std::nullopt;
  std::string error;
};

} // namespace ledger

#include "ledger/core/Result.tpp"
