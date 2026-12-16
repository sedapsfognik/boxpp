#pragma once

// boxpp::ServiceResult<T> — what a service's operation returns: its value, or the ServiceError that says why
// there is none. A handler answers it in one line, `return Result::of(service.findNote(id));`:
// the value as the endpoint's 2xx, the failure as the status its kind maps to (ServiceErrors.hpp).
//
//   boxpp::ServiceResult<Note> DemoService::findNote(const boxpp::Uuid& id) noexcept
//   {
//     …
//     if (!found) { return boxpp::ServiceResult<Note>::ofError(boxpp::notFound("no note " + id.value())); }
//     return boxpp::ServiceResult<Note>::of(*found);
//   }
//
// boxpp::ServiceResult<void> is an operation with no value (an HTTP `none` 2xx): done, or its failure.

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/boxpp/StorageError.hpp"

#include <optional>

#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/storage/StorageResult.hpp>

namespace boxpp
{

/// A value an operation may refuse to give: `value` when ok(), `failure` otherwise.
template<typename T>
struct ServiceResult
{
  /// The value.
  static ServiceResult of(T value) noexcept;
  /// The model its validator made (a model's validator returns a CreateResult): one it refused is
  /// an Internal failure carrying the refusal (a stored value the model refuses, or a bug). `Made`
  /// is T (a CreateResult of anything else doesn't compile): a template only so that a braced value,
  /// `of({})` (an empty vector, a model's Fields), can't also mean a CreateResult and is T's.
  template<typename Made>
  static ServiceResult of(const CreateResult<Made>& made) noexcept;
  /// What its storage answered: the value, or the storage failure as asServiceError() maps it, for an
  /// operation whose whole answer is one storage call. `Stored` is T, a template for the same reason as
  /// CreateResult's. Code that goes on with the value keeps the StorageResult and fails with its failure.
  template<typename Stored>
  static ServiceResult of(const StorageResult<Stored>& stored) noexcept;
  /// Why there is no value.
  static ServiceResult ofError(ServiceError failure) noexcept;
  /// The same for a storage call that failed, as asServiceError() maps it:
  /// `if (!rows.ok()) { return ServiceResult<bool>::ofError(*rows.error); }`.
  static ServiceResult ofError(const StorageError& failure) noexcept;

  bool ok() const noexcept;

  std::optional<T> value              = std::nullopt;
  std::optional<ServiceError> failure = std::nullopt;
};

/// An operation with no value: done (ok()), or its failure.
template<>
struct ServiceResult<void>
{
  /// Done.
  static ServiceResult of() noexcept;
  /// What its storage answered: done, or the storage failure as asServiceError() maps it.
  static ServiceResult of(const StorageResult<void>& stored) noexcept;
  /// Why it wasn't done.
  static ServiceResult ofError(ServiceError failure) noexcept;
  /// The same for a storage call that failed, as asServiceError() maps it.
  static ServiceResult ofError(const StorageError& failure) noexcept;

  bool ok() const noexcept;

  std::optional<ServiceError> failure = std::nullopt;
};

} // namespace boxpp

#include <boxpp/service/ServiceResult.tpp>
