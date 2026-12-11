#pragma once

// Errors are values (boxpp's error model, .claude/rules/cpp-code.md): nothing in the ledger throws.
// The storage reports a failure as a StorageFailure; a third-party library that throws (sqlpp11) is
// caught in the storage, the one place that calls it.

#include "generated/cpp/enums/StorageFault.hpp"

#include <optional>
#include <string>
#include <utility>

namespace ledger
{

using StorageFault = ledger_api::StorageFault;

struct StorageFailure
{
  StorageFault fault{};
  std::string message;
};

// What a storage call returned: `value` when ok(), `failure` otherwise.
template<class T>
struct StorageResult
{
  T value{};
  std::optional<StorageFailure> failure = std::nullopt;

  bool ok() const noexcept
  {
    return !failure.has_value();
  }

  static StorageResult of(T v) noexcept
  {
    return StorageResult{
      .value   = std::move(v),
      .failure = std::nullopt,
    };
  }

  static StorageResult fail(StorageFailure f) noexcept
  {
    return StorageResult{
      .value   = T{},
      .failure = std::move(f),
    };
  }

  static StorageResult fail(StorageFault fault, std::string message) noexcept
  {
    return fail(StorageFailure{
      .fault   = fault,
      .message = std::move(message),
    });
  }
};

// A storage call with no value: nullopt is success.
using StorageStatus = std::optional<StorageFailure>;

inline StorageFailure storageFailure(StorageFault fault, std::string message) noexcept
{
  return StorageFailure{
    .fault   = fault,
    .message = std::move(message),
  };
}

// The ledger's reads (committed data) answer the same way.
template<class T>
using ReadResult = StorageResult<T>;

// A value that a template or the catalog may refuse to build: `value` when ok(), `error` otherwise.
template<class T>
struct Result
{
  std::optional<T> value = std::nullopt;
  std::string error;

  bool ok() const noexcept
  {
    return value.has_value();
  }

  static Result of(T v) noexcept
  {
    return Result{
      .value = std::move(v),
      .error = {},
    };
  }

  static Result fail(std::string e) noexcept
  {
    return Result{
      .value = std::nullopt,
      .error = std::move(e),
    };
  }
};

} // namespace ledger
