#pragma once

#include "StorageFailure.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <optional>
#include <string>

namespace ledger
{

// What a storage call returned: `value` when ok(), `failure` otherwise. Errors are values (boxpp's
// error model, .claude/rules/cpp-code.md): nothing in the ledger throws, and a library that throws
// (sqlpp11) is caught in the storage, the one place that calls it.
template<class T>
struct StorageResult
{
  bool ok() const noexcept;

  static StorageResult of(T value) noexcept;
  static StorageResult fail(StorageFailure failure) noexcept;
  static StorageResult fail(StorageFault fault, const std::string& message) noexcept;

  std::optional<T> value                = std::nullopt;
  std::optional<StorageFailure> failure = std::nullopt;
};

// What one of the ledger's reads (committed data) returned: it answers as the storage does.
template<class T>
using ReadResult = StorageResult<T>;

} // namespace ledger

#include "ledger/core/StorageResult.tpp"
