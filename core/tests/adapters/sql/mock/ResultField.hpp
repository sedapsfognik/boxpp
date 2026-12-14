#pragma once

namespace mock_sqlpp
{

/// A result field shaped like sqlpp11's result_field_t: the column `AliasTag` names
/// (BOXPP_MOCK_COLUMN) holding a CppType, or SQL NULL.
template<typename AliasTag, typename CppType>
struct ResultField
{
  struct _alias_t : AliasTag
  {
  };

  CppType value() const;
  bool is_null() const;

  CppType stored{};
  bool null = false;
};

} // namespace mock_sqlpp

#include "ResultField.tpp"
