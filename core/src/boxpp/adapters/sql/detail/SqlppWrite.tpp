#pragma once

#include <tuple>
#include <utility>

#include <boxpp/adapters/sql/detail/SqlppColumnValue.hpp>
#include <sqlpp11/insert.h>
#include <sqlpp11/type_traits.h>
#include <sqlpp11/update.h>

#include <string_view>

namespace boxpp::detail
{

template<typename Table, typename Visitor>
void forEachColumn(Visitor&& visit)
{
  std::apply(
    [&visit](const auto&... columns)
    {
      (visit(columns), ...);
    },
    typename Table::_column_tuple_t{});
}

template<typename Column>
constexpr bool isIdColumn() noexcept
{
  return std::string_view{Column::_alias_t::_literal} == std::string_view{"id"};
}

template<typename Column>
constexpr bool isIntegralIdColumn() noexcept
{
  return isIdColumn<Column>() && (sqlpp::is_integral_t<Column>::value || sqlpp::is_unsigned_integral_t<Column>::value);
}

template<typename Table, typename Use>
bool withIntegralIdColumn(Use&& use)
{
  bool found = false;
  forEachColumn<Table>(
    [&](const auto& column)
    {
      if constexpr (isIntegralIdColumn<std::decay_t<decltype(column)>>())
      {
        use(column);
        found = true;
      }
    });

  return found;
}

template<typename Assignments, typename Column>
void addAssignment(Assignments& assignments,
                   const Column& column,
                   const std::map<std::string, SqlppRowWriterBase::FieldValue, std::less<>>& fields,
                   std::optional<std::string>& error)
{
  const char* const columnName = Column::_alias_t::_literal;
  const auto field             = fields.find(columnName);
  if (field == fields.end())
  {
    return;
  }

  // The column's C++ type in sqlpp11: int64_t, uint64_t, double, std::string, bool or a time_point.
  using ColumnValue = typename sqlpp::value_type_of<typename Column::_spec_t>::_cpp_value_type;
  std::optional<ColumnValue> value;
  if (!columnValue(field->second, value))
  {
    error = "Field '" + std::string(columnName) + "' is not a number";
  }

  if (value)
  {
    assignments.add(column = *value);
  }
}

template<typename Table, typename Insert>
std::optional<std::string> addInsertAssignments(Insert& insert, const std::map<std::string, SqlppRowWriterBase::FieldValue, std::less<>>& fields)
{
  std::optional<std::string> error;
  forEachColumn<Table>(
    [&](const auto& column)
    {
      if constexpr (!sqlpp::must_not_insert_t<typename std::decay_t<decltype(column)>::_spec_t>::value)
      {
        addAssignment(insert.insert_list, column, fields, error);
      }
    });

  return error;
}

template<typename Connection, typename Table>
CommitResult runSqlppUpdate(const SqlppRowWriterBase& writer, Connection& connection)
{
  const Table table{};
  const uint64_t rowId = writer.updateId().value_or(0);
  auto update          = sqlpp::dynamic_update(connection, table).dynamic_set().dynamic_where();
  std::optional<std::string> error;
  bool hasIdColumn = false;
  forEachColumn<Table>(
    [&](const auto& column)
    {
      using Column = std::decay_t<decltype(column)>;
      if constexpr (!sqlpp::must_not_update_t<typename Column::_spec_t>::value)
      {
        addAssignment(update.assignments, column, writer.fields(), error);
      }

      if constexpr (isIdColumn<Column>())
      {
        update.where.add(column == rowId);
        hasIdColumn = true;
      }
    });

  if (!hasIdColumn)
  {
    return CommitResult{0, error}; // table has no 'id' column — nothing to update
  }

  if (error)
  {
    return CommitResult{std::nullopt, error};
  }

  connection(update);
  return CommitResult{static_cast<int64_t>(rowId), std::nullopt};
}

} // namespace boxpp::detail
