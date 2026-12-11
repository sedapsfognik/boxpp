#pragma once

#include <optional>
#include <string>
#include <utility>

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
  std::optional<T> value;
  std::optional<std::string> error;

  bool ok() const noexcept
  {
    return !error.has_value();
  }
};

namespace detail
{

/// The one way generated code builds a strong type without re-validating it.
///
/// Strong types (generated from spec/types, plus boxpp::Uuid and boxpp::Base64)
/// have private constructors; their public way in is create(), which validates.
/// Generated validators check the wire value with the field's validator first
/// and then wrap it here; a model whose fields fail validation is never built.
/// Not for application code.
struct StrongTypeAccess
{
  template<typename T, typename V>
  static T make(V&& value) noexcept
  {
    return T(typename T::value_type(std::forward<V>(value)));
  }

  /// A member placeholder for default-constructed models before they are filled.
  template<typename T>
  static T placeholder() noexcept
  {
    return T(typename T::value_type{});
  }
};

} // namespace detail
} // namespace boxpp
