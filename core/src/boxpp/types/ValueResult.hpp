#pragma once

#include <optional>
#include <string>

namespace boxpp
{

/// Result of creating a value type (a strong type) from a primitive: either a
/// value or the validation error. Never both, never neither.
///
///   auto [id, err] = NoteId::create(42);
///   if (err) { /* *err says why */ }
template<typename T>
struct ValueResult
{
  bool ok() const noexcept;

  std::optional<T> value;
  std::optional<std::string> error;
};

} // namespace boxpp

#include "ValueResult.tpp"
