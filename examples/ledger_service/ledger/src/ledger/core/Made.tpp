#pragma once

namespace ledger
{

template<class Model>
Result<Model> made(const boxpp::CreateResult<Model>& created) noexcept
{
  return created.model ? Result<Model>::of(*created.model) : Result<Model>::fail(created.error.value_or("invalid"));
}

template<class T>
Result<T> made(const boxpp::ValueResult<T>& created) noexcept
{
  return created.value ? Result<T>::of(*created.value) : Result<T>::fail(created.error.value_or("invalid"));
}

} // namespace ledger
