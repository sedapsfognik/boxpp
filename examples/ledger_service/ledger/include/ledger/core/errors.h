#pragma once

// Errors are values (boxpp's error model, .claude/rules/cpp-code.md): nothing in the ledger throws.
// The storage reports a failure as a StorageFailure (a generated model,
// protocol/spec/models/core/StorageFailure.yaml); a third-party library that throws (sqlpp11) is
// caught in the storage, the one place that calls it. StorageResult and Result are the two generic
// carriers of "a value or why not": class templates, not data, so they stay hand-written.

#include "StorageFailure.hpp"
#include "StorageFailureValidator.hpp"
#include "generated/cpp/enums/StorageFault.hpp"
#include "generated/cpp/types/Message.hpp"
#include "generated/cpp/types/Refusal.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include <boxpp/fatal.hpp>
#include <boxpp/types/strong_type.hpp>

#include <string_view>
#include <type_traits>

namespace ledger
{

using ledger_api::Message; // words for people: a storage failure, a reconciliation finding
using ledger_api::Refusal; // why an operation was refused
using StorageFault = ledger_api::StorageFault;

// A storage failure from its fault and words. Empty or over-long words still make a failure (cut,
// or "storage failure"): a failure always reaches its caller.
StorageFailure storageFailure(StorageFault fault, const std::string& message) noexcept;

// What a storage call returned: `value` when ok(), `failure` otherwise.
template<class T>
struct StorageResult
{
  std::optional<T> value                = std::nullopt;
  std::optional<StorageFailure> failure = std::nullopt;

  bool ok() const noexcept
  {
    return !failure.has_value() && value.has_value();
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
      .value   = std::nullopt,
      .failure = std::move(f),
    };
  }

  static StorageResult fail(StorageFault fault, const std::string& message) noexcept
  {
    return fail(storageFailure(fault, message));
  }
};

// A storage call with no value: nullopt is success.
using StorageStatus = std::optional<StorageFailure>;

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

// A generated model from its validator's answer, as a Result: the model by value, or the
// validator's words. The one bridge from boxpp's CreateResult to the ledger's results:
//   const auto draft = made(JournalEntryDraftValidator::create({ .template_id = …, … }));
template<class CreateResult>
auto made(const CreateResult& r) noexcept -> Result<std::decay_t<decltype(*r.model)>>
{
  using M = std::decay_t<decltype(*r.model)>;
  return r.model ? Result<M>::of(*r.model) : Result<M>::fail(r.error.value_or("invalid"));
}

// The same for a strong type: `made(PositiveCents::create(amount))`.
template<class T>
Result<T> made(const boxpp::ValueResult<T>& r) noexcept
{
  return r.value ? Result<T>::of(*r.value) : Result<T>::fail(r.error.value_or("invalid"));
}

// A model built only from parts that are already valid (another model's fields, enums, words cut to
// their type): its validator can't refuse it, so a refusal is a programming error and stops the
// process (boxpp::fatal), like the generated toAncestor().
template<class CreateResult>
auto certain(const CreateResult& r, std::string_view what) noexcept -> std::decay_t<decltype(*r.model)>
{
  if (!r.model)
  {
    boxpp::fatal(std::string(what) + ": " + r.error.value_or("invalid"));
  }
  return *r.model;
}

// The same for a strong type built from a value that fits it (a RefId as an AccountRef, a player's
// id as an OwnerId): `certain(AccountRef::create(text), "an account ref")`.
template<class T>
T certain(const boxpp::ValueResult<T>& r, std::string_view what) noexcept
{
  if (!r.value)
  {
    boxpp::fatal(std::string(what) + ": " + r.error.value_or("invalid"));
  }
  return *r.value;
}

// The value of a storage call that went through, or nullptr (then failureOf() says why).
template<class T>
const T* valueOf(const StorageResult<T>& r) noexcept
{
  return r.ok() ? &*r.value : nullptr;
}

// Why a storage call has no value: its failure, or Failed when the storage returned neither.
template<class T>
StorageFailure failureOf(const StorageResult<T>& r) noexcept
{
  return r.failure ? *r.failure : storageFailure(StorageFault::Failed, "the storage returned no value");
}

// Words for a model's text field: at most `maxBytes`, cut at a UTF-8 character boundary, never
// dropped. Refusal and Message are the ledger's words for people; empty words become "-".
std::string cut(const std::string& words, std::uint64_t maxBytes) noexcept;
Refusal refusal(const std::string& why) noexcept;
Message message(const std::string& words) noexcept;

} // namespace ledger
