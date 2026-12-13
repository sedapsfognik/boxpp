#pragma once

namespace mock_sqlpp
{

template<typename AliasTag, typename CppType>
CppType ResultField<AliasTag, CppType>::value() const
{
  return stored;
}

template<typename AliasTag, typename CppType>
bool ResultField<AliasTag, CppType>::is_null() const
{
  return null;
}

} // namespace mock_sqlpp
