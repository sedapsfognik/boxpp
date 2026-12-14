#pragma once

namespace boxpp::detail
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
  /// A T holding `value` (converted to T::value_type), not validated again.
  template<typename T, typename V>
  static T make(V&& value) noexcept;

  /// A member placeholder for default-constructed models before they are filled.
  template<typename T>
  static T placeholder() noexcept;
};

} // namespace boxpp::detail

#include "StrongTypeAccess.tpp"
