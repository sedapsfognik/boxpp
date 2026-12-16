#pragma once

// boxpp::StorageResult<T> — what a storage call returns: its value, or the StorageError that says why
// there is none (service/spec/models/StorageError.yaml). Every service's storage answers in it; a
// service's operation turns it into its ServiceResult in one line, `return ServiceResult<Note>::of(storage_.note(id));`
// (ServiceResult.hpp), which answers the failure as asServiceError() maps its type.
//
//   boxpp::StorageResult<Note> NotesStorage::note(const boxpp::Uuid& id) noexcept
//   {
//     …
//     if (!row) { return boxpp::StorageResult<Note>::ofError(boxpp::StorageErrorType::Unavailable, "no note " + id.value()); }
//     return boxpp::StorageResult<Note>::of(*note);
//   }
//
// boxpp::StorageResult<void> is a call with no value (a write, COMMIT): done, or its failure.

#include "generated/cpp/boxpp/StorageError.hpp"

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
  static StorageResult ofError(StorageError failure) noexcept;
  /// The same, from its type and words (storageError()).
  static StorageResult ofError(StorageErrorType type, const std::string& message) noexcept;
  bool ok() const noexcept;

  std::optional<T> value              = std::nullopt;
  std::optional<StorageError> failure = std::nullopt;
};

/// A storage call with no value: done (ok()), or its failure.
template<>
struct StorageResult<void>
{
  /// Done.
  static StorageResult of() noexcept;
  /// Why it wasn't done.
  static StorageResult ofError(StorageError failure) noexcept;
  /// The same, from its type and words (storageError()).
  static StorageResult ofError(StorageErrorType type, const std::string& message) noexcept;
  bool ok() const noexcept;

  std::optional<StorageError> failure = std::nullopt;
};

} // namespace boxpp

#include <boxpp/service/storage/StorageResult.tpp>
