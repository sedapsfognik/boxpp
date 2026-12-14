#pragma once

#include <utility>

namespace mock_sqlpp
{

template<typename... Fields>
ResultRow<Fields...>::ResultRow(Fields... fields) : fields_(std::move(fields)...)
{
}

template<typename... Fields>
template<typename Callable>
void ResultRow<Fields...>::_apply(const Callable& callable) const
{
  std::apply(
    [&callable](const auto&... fields)
    {
      (callable(fields), ...);
    },
    fields_);
}

} // namespace mock_sqlpp
