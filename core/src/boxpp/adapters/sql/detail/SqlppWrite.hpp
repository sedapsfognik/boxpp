#pragma once

#include <map>
#include <optional>
#include <string>

#include <boxpp/adapters/CommitResult.hpp>
#include <boxpp/adapters/sql/SqlppRowWriterBase.hpp>

// The database-agnostic half of a SqlppRowWriterBase's INSERT or UPDATE through sqlpp11:
// what MysqlSqlppRowWriter and PostgresSqlppRowWriter share. Included only where sqlpp11 is.
//
// A Table is a sqlpp11 table type (a ddl2cpp-generated struct); its columns are the
// default-constructed members of Table::_column_tuple_t.
namespace boxpp::detail
{

/// Calls `visit(column)` for every column of Table, in declaration order.
template<typename Table, typename Visitor>
void forEachColumn(Visitor&& visit);

/// Whether the column is the table's `id` column, and whether it is an integer one.
template<typename Column>
constexpr bool isIdColumn() noexcept;
template<typename Column>
constexpr bool isIntegralIdColumn() noexcept;

/// Calls `use(idColumn)` with Table's integer `id` column; false when there is none.
template<typename Table, typename Use>
bool withIntegralIdColumn(Use&& use);

/// Adds `column = <its field>` to `assignments` (an INSERT's insert_list, an UPDATE's
/// assignments) when `fields` has the column's field. `error` is set when the field is text
/// that isn't the column's number.
template<typename Assignments, typename Column>
void addAssignment(Assignments& assignments,
                   const Column& column,
                   const std::map<std::string, SqlppRowWriterBase::FieldValue, std::less<>>& fields,
                   std::optional<std::string>& error);

/// Adds every field to the dynamic INSERT `insert` (columns the database fills, which
/// sqlpp11 marks must_not_insert, are left out); the error of a field that isn't its
/// column's number.
template<typename Table, typename Insert>
std::optional<std::string> addInsertAssignments(Insert& insert, const std::map<std::string, SqlppRowWriterBase::FieldValue, std::less<>>& fields);

/// The UPDATE ... WHERE id = <the writer's row id>; the same for every database.
/// sqlpp11 throws on a database error: the caller catches it.
template<typename Connection, typename Table>
CommitResult runSqlppUpdate(const SqlppRowWriterBase& writer, Connection& connection);

} // namespace boxpp::detail

#include "SqlppWrite.tpp"
