#pragma once

// boxpp::Failure — what a result macro (ResultMacros.hpp) returns: a ServiceError on its way out of the
// enclosing function, as whatever that function answers. It becomes a ServiceResult<T> for an operation
// or a step, and the std::optional<ServiceError> of a step that answers only a refusal. This is
// std::expected's std::unexpected: the one place an error turns into a result, so a line never spells
// ServiceResult<T>::ofError(…).

#include "generated/cpp/boxpp/ServiceError.hpp"

#include <optional>

#include <boxpp/service/ServiceResult.hpp>

namespace boxpp
{

/// A failure the enclosing function answers.
struct Failure
{
  /// The enclosing operation's or step's result, failed.
  template<typename T>
  operator ServiceResult<T>() const noexcept;

  /// The refusal of a step that answers only a refusal (nothing when it lets the operation go on).
  operator std::optional<ServiceError>() const noexcept;

  ServiceError error;
};

} // namespace boxpp

#include <boxpp/service/Failure.tpp>
