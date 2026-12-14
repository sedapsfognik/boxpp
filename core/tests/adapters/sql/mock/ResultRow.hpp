#pragma once

#include <tuple>

namespace mock_sqlpp
{

/// A result row shaped like sqlpp11's result_row_t: _apply() calls a function with each field.
/// Built from its fields, `ResultRow(IdField{1, false}, NameField{"a", false})`.
template<typename... Fields>
class ResultRow
{
public:
  explicit ResultRow(Fields... fields);

  template<typename Callable>
  void _apply(const Callable& callable) const;

private:
  std::tuple<Fields...> fields_;
};

} // namespace mock_sqlpp

#include "ResultRow.tpp"
