#pragma once

namespace ledger
{

template<class Model>
Result<Model> asResult(const boxpp::CreateResult<Model>& created) noexcept
{
  return created.model ? Result<Model>::of(*created.model) : Result<Model>::fail(created.error.value_or("invalid"));
}

template<class T>
Result<T> asResult(const boxpp::ValueResult<T>& created) noexcept
{
  return created.value ? Result<T>::of(*created.value) : Result<T>::fail(created.error.value_or("invalid"));
}

} // namespace ledger
