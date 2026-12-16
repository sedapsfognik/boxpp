#pragma once

// boxpp::StorageResult<T> — what a storage call returns: its value, or the StorageFailure that says why
// there is none (service/spec/models/StorageFailure.yaml). Every service's storage answers in it; a
// service's operation turns it into its ServiceResult in one line, `return ServiceResult<Note>::of(storage_.note(id));`
// (ServiceResult.hpp), which answers the failure as asFailure() maps its fault.
//
//   boxpp::StorageResult<Note> NotesStorage::note(const boxpp::Uuid& id) noexcept
//   {
//     …
//     if (!row) { return boxpp::StorageResult<Note>::fail(boxpp::StorageFault::Failed, "no note " + id.value()); }
//     return boxpp::StorageResult<Note>::of(*note);
//   }
//
// boxpp::StorageResult<void> is a call with no value (a write, COMMIT): done, or its failure.

#include "generated/cpp/boxpp/StorageFailure.hpp"

#include <optional>
#include <string>

namespace boxpp
{

/// A storage call's answer: `value` when ok(), `failure` otherwise.
template<typename T>
struct StorageResult
{
  /// The value.
  static StorageResult of(T value) noexcept;
  /// Why there is no value.
  static StorageResult fail(StorageFailure failure) noexcept;
  /// The same, from its fault and words (storageFailure()).
  static StorageResult fail(StorageFault fault, const std::string& message) noexcept;
  bool ok() const noexcept;

  std::optional<T> value                = std::nullopt;
  std::optional<StorageFailure> failure = std::nullopt;
};

/// A storage call with no value: done (ok()), or its failure.
template<>
struct StorageResult<void>
{
  /// Done.
  static StorageResult of() noexcept;
  /// Why it wasn't done.
  static StorageResult fail(StorageFailure failure) noexcept;
  /// The same, from its fault and words (storageFailure()).
  static StorageResult fail(StorageFault fault, const std::string& message) noexcept;
  bool ok() const noexcept;

  std::optional<StorageFailure> failure = std::nullopt;
};

} // namespace boxpp

#include <boxpp/service/storage/StorageResult.tpp>
