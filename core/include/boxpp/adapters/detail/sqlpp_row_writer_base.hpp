#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <variant>

#include <boxpp/adapters/data_writer.hpp>
#include <boxpp/adapters/detail/number_text.hpp>

#include <initializer_list>
#include <string_view>

namespace boxpp
{
namespace detail
{

// Database-agnostic part of the sqlpp11 row writers.
//
// Not used directly: pick the writer for the target database —
// MysqlSqlppRowWriter or PostgresSqlppRowWriter. The validator's write() calls
// the setXxxField() methods, which only collect the values; commit() then runs
// one INSERT (no row id given) or UPDATE ... WHERE id = <row id> through the
// executor the database-specific writer installs.
class SqlppRowWriterBase : public IDataWriter
{
public:
  using FieldValue = std::variant<int64_t, uint64_t, double, std::string, bool>;
  using Executor   = std::function<CommitResult(const SqlppRowWriterBase&)>;

  ~SqlppRowWriterBase() noexcept override = default;

  SqlppRowWriterBase(const SqlppRowWriterBase&)            = delete;
  SqlppRowWriterBase& operator=(const SqlppRowWriterBase&) = delete;

  void setExecutor(Executor exec) noexcept;
  bool hasExecutor() const noexcept;

  SqlppRowWriterBase& skip(std::initializer_list<std::string_view> fields) noexcept;
  bool empty() const noexcept;
  std::uint64_t size() const noexcept;
  const std::map<std::string, FieldValue, std::less<>>& fields() const noexcept;

  bool isUpdate() const noexcept;
  /// Returns the row id when in update mode, or nullopt when in insert mode.
  std::optional<uint64_t> updateId() const noexcept;
  const std::optional<uint64_t>& id() const noexcept;

  std::optional<std::string> setInt8Field(std::string_view fieldName, int8_t value) noexcept override;
  std::optional<std::string> setInt16Field(std::string_view fieldName, int16_t value) noexcept override;
  std::optional<std::string> setInt32Field(std::string_view fieldName, int32_t value) noexcept override;
  std::optional<std::string> setInt64Field(std::string_view fieldName, int64_t value) noexcept override;

  std::optional<std::string> setUInt8Field(std::string_view fieldName, uint8_t value) noexcept override;
  std::optional<std::string> setUInt16Field(std::string_view fieldName, uint16_t value) noexcept override;
  std::optional<std::string> setUInt32Field(std::string_view fieldName, uint32_t value) noexcept override;
  std::optional<std::string> setUInt64Field(std::string_view fieldName, uint64_t value) noexcept override;

  std::optional<std::string> setStringField(std::string_view fieldName, const std::string& value) noexcept override;

  std::optional<std::string> setBoolField(std::string_view fieldName, bool value) noexcept override;

  std::optional<std::string> setF32Field(std::string_view fieldName, float value) noexcept override;
  std::optional<std::string> setF64Field(std::string_view fieldName, double value) noexcept override;

  std::optional<std::string> setRawJsonField(std::string_view fieldName, const std::string& jsonStr) noexcept override;

  /// Runs the INSERT/UPDATE: the inserted (or updated) row id, no id when there
  /// is no executor or nothing to write, or the database's error.
  CommitResult commit() noexcept override;

protected:
  SqlppRowWriterBase() = default;
  explicit SqlppRowWriterBase(uint64_t id) noexcept;

  SqlppRowWriterBase(SqlppRowWriterBase&&)            = default;
  SqlppRowWriterBase& operator=(SqlppRowWriterBase&&) = default;

private:
  bool isSkipped(std::string_view fieldName) const noexcept;

  std::optional<uint64_t> id_;
  Executor executor_;
  std::set<std::string, std::less<>> skipFields_;
  std::map<std::string, FieldValue, std::less<>> fields_;
};

} // namespace detail
} // namespace boxpp

#if __has_include(<sqlpp11/insert.h>)

#include <chrono>
#include <tuple>
#include <utility>
#include <variant>

#include <boxpp/model/model_validator.hpp>
#include <sqlpp11/insert.h>
#include <sqlpp11/type_traits.h>
#include <sqlpp11/update.h>

#include <initializer_list>
#include <string_view>
#include <type_traits>

namespace boxpp
{

namespace detail
{

// Helper trait to detect any std::chrono::time_point specialization
template<typename T>
struct IsChronoTimePoint : std::false_type
{
};

template<typename Clock, typename Duration>
struct IsChronoTimePoint<std::chrono::time_point<Clock, Duration>> : std::true_type
{
};

/// Adds `col = val` to the INSERT; false when a text value doesn't convert to the column's number.
template<typename CppType, typename InsertStmt, typename Column>
bool addInsertAssignment(InsertStmt& stmt, const Column& col, const SqlppRowWriterBase::FieldValue& val)
{
  bool converted = true;
  if constexpr (std::is_same_v<CppType, int64_t>)
  {
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, int64_t>)
        {
          stmt.insert_list.add(col = v);
        }
        else if constexpr (std::is_same_v<T, uint64_t>)
        {
          stmt.insert_list.add(col = static_cast<int64_t>(v));
        }
        else if constexpr (std::is_same_v<T, double>)
        {
          stmt.insert_list.add(col = static_cast<int64_t>(v));
        }
        else if constexpr (std::is_same_v<T, bool>)
        {
          stmt.insert_list.add(col = static_cast<int64_t>(v ? 1 : 0));
        }
        else if constexpr (std::is_same_v<T, std::string>)
        {
          if (const auto n = numberFromText<int64_t>(v))
          {
            stmt.insert_list.add(col = *n);
          }
          else
          {
            converted = false;
          }
        }
      },
      val);
  }
  else if constexpr (std::is_same_v<CppType, uint64_t>)
  {
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, uint64_t>)
        {
          stmt.insert_list.add(col = v);
        }
        else if constexpr (std::is_same_v<T, int64_t>)
        {
          stmt.insert_list.add(col = static_cast<uint64_t>(v));
        }
        else if constexpr (std::is_same_v<T, double>)
        {
          stmt.insert_list.add(col = static_cast<uint64_t>(v));
        }
        else if constexpr (std::is_same_v<T, bool>)
        {
          stmt.insert_list.add(col = static_cast<uint64_t>(v ? 1 : 0));
        }
        else if constexpr (std::is_same_v<T, std::string>)
        {
          if (const auto n = numberFromText<uint64_t>(v))
          {
            stmt.insert_list.add(col = *n);
          }
          else
          {
            converted = false;
          }
        }
      },
      val);
  }
  else if constexpr (std::is_same_v<CppType, double>)
  {
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, double>)
        {
          stmt.insert_list.add(col = v);
        }
        else if constexpr (std::is_same_v<T, int64_t>)
        {
          stmt.insert_list.add(col = static_cast<double>(v));
        }
        else if constexpr (std::is_same_v<T, uint64_t>)
        {
          stmt.insert_list.add(col = static_cast<double>(v));
        }
        else if constexpr (std::is_same_v<T, bool>)
        {
          stmt.insert_list.add(col = static_cast<double>(v ? 1.0 : 0.0));
        }
        else if constexpr (std::is_same_v<T, std::string>)
        {
          if (const auto n = numberFromText<double>(v))
          {
            stmt.insert_list.add(col = *n);
          }
          else
          {
            converted = false;
          }
        }
      },
      val);
  }
  else if constexpr (std::is_same_v<CppType, std::string>)
  {
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, std::string>)
        {
          stmt.insert_list.add(col = v);
        }
        else if constexpr (std::is_same_v<T, int64_t>)
        {
          stmt.insert_list.add(col = std::to_string(v));
        }
        else if constexpr (std::is_same_v<T, uint64_t>)
        {
          stmt.insert_list.add(col = std::to_string(v));
        }
        else if constexpr (std::is_same_v<T, double>)
        {
          stmt.insert_list.add(col = std::to_string(v));
        }
        else if constexpr (std::is_same_v<T, bool>)
        {
          stmt.insert_list.add(col = std::string(v ? "1" : "0"));
        }
      },
      val);
  }
  else if constexpr (std::is_same_v<CppType, bool>)
  {
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, bool>)
        {
          stmt.insert_list.add(col = v);
        }
        else if constexpr (std::is_same_v<T, int64_t>)
        {
          stmt.insert_list.add(col = (v != 0));
        }
        else if constexpr (std::is_same_v<T, uint64_t>)
        {
          stmt.insert_list.add(col = (v != 0));
        }
        else if constexpr (std::is_same_v<T, double>)
        {
          stmt.insert_list.add(col = (v != 0.0));
        }
        else if constexpr (std::is_same_v<T, std::string>)
        {
          stmt.insert_list.add(col = (!v.empty() && v != "0" && v != "false"));
        }
      },
      val);
  }
  else if constexpr (IsChronoTimePoint<CppType>::value)
  {
    // Any std::chrono::time_point column (microsecond_point, day_point, …) from
    // the model's `timestamp` value, milliseconds since the Unix epoch.
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, int64_t>)
        {
          // The model's `timestamp` value: milliseconds since the Unix epoch.
          const CppType tp(std::chrono::floor<typename CppType::duration>(std::chrono::milliseconds(v)));
          stmt.insert_list.add(col = tp);
        }
      },
      val);
  }
  else
  {
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_integral_v<CppType> && std::is_same_v<T, int64_t>)
        {
          stmt.insert_list.add(col = static_cast<CppType>(v));
        }
        else if constexpr (std::is_integral_v<CppType> && std::is_same_v<T, uint64_t>)
        {
          stmt.insert_list.add(col = static_cast<CppType>(v));
        }
        else if constexpr (std::is_floating_point_v<CppType> && std::is_same_v<T, double>)
        {
          stmt.insert_list.add(col = static_cast<CppType>(v));
        }
      },
      val);
  }
  return converted;
}

/// Adds `col = val` to the UPDATE; false when a text value doesn't convert to the column's number.
template<typename CppType, typename UpdateStmt, typename Column>
bool addUpdateAssignment(UpdateStmt& stmt, const Column& col, const SqlppRowWriterBase::FieldValue& val)
{
  bool converted = true;
  if constexpr (std::is_same_v<CppType, int64_t>)
  {
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, int64_t>)
        {
          stmt.assignments.add(col = v);
        }
        else if constexpr (std::is_same_v<T, uint64_t>)
        {
          stmt.assignments.add(col = static_cast<int64_t>(v));
        }
        else if constexpr (std::is_same_v<T, double>)
        {
          stmt.assignments.add(col = static_cast<int64_t>(v));
        }
        else if constexpr (std::is_same_v<T, bool>)
        {
          stmt.assignments.add(col = static_cast<int64_t>(v ? 1 : 0));
        }
        else if constexpr (std::is_same_v<T, std::string>)
        {
          if (const auto n = numberFromText<int64_t>(v))
          {
            stmt.assignments.add(col = *n);
          }
          else
          {
            converted = false;
          }
        }
      },
      val);
  }
  else if constexpr (std::is_same_v<CppType, uint64_t>)
  {
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, uint64_t>)
        {
          stmt.assignments.add(col = v);
        }
        else if constexpr (std::is_same_v<T, int64_t>)
        {
          stmt.assignments.add(col = static_cast<uint64_t>(v));
        }
        else if constexpr (std::is_same_v<T, double>)
        {
          stmt.assignments.add(col = static_cast<uint64_t>(v));
        }
        else if constexpr (std::is_same_v<T, bool>)
        {
          stmt.assignments.add(col = static_cast<uint64_t>(v ? 1 : 0));
        }
        else if constexpr (std::is_same_v<T, std::string>)
        {
          if (const auto n = numberFromText<uint64_t>(v))
          {
            stmt.assignments.add(col = *n);
          }
          else
          {
            converted = false;
          }
        }
      },
      val);
  }
  else if constexpr (std::is_same_v<CppType, double>)
  {
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, double>)
        {
          stmt.assignments.add(col = v);
        }
        else if constexpr (std::is_same_v<T, int64_t>)
        {
          stmt.assignments.add(col = static_cast<double>(v));
        }
        else if constexpr (std::is_same_v<T, uint64_t>)
        {
          stmt.assignments.add(col = static_cast<double>(v));
        }
        else if constexpr (std::is_same_v<T, bool>)
        {
          stmt.assignments.add(col = static_cast<double>(v ? 1.0 : 0.0));
        }
        else if constexpr (std::is_same_v<T, std::string>)
        {
          if (const auto n = numberFromText<double>(v))
          {
            stmt.assignments.add(col = *n);
          }
          else
          {
            converted = false;
          }
        }
      },
      val);
  }
  else if constexpr (std::is_same_v<CppType, std::string>)
  {
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, std::string>)
        {
          stmt.assignments.add(col = v);
        }
        else if constexpr (std::is_same_v<T, int64_t>)
        {
          stmt.assignments.add(col = std::to_string(v));
        }
        else if constexpr (std::is_same_v<T, uint64_t>)
        {
          stmt.assignments.add(col = std::to_string(v));
        }
        else if constexpr (std::is_same_v<T, double>)
        {
          stmt.assignments.add(col = std::to_string(v));
        }
        else if constexpr (std::is_same_v<T, bool>)
        {
          stmt.assignments.add(col = std::string(v ? "1" : "0"));
        }
      },
      val);
  }
  else if constexpr (std::is_same_v<CppType, bool>)
  {
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, bool>)
        {
          stmt.assignments.add(col = v);
        }
        else if constexpr (std::is_same_v<T, int64_t>)
        {
          stmt.assignments.add(col = (v != 0));
        }
        else if constexpr (std::is_same_v<T, uint64_t>)
        {
          stmt.assignments.add(col = (v != 0));
        }
        else if constexpr (std::is_same_v<T, double>)
        {
          stmt.assignments.add(col = (v != 0.0));
        }
        else if constexpr (std::is_same_v<T, std::string>)
        {
          stmt.assignments.add(col = (!v.empty() && v != "0" && v != "false"));
        }
      },
      val);
  }
  else if constexpr (IsChronoTimePoint<CppType>::value)
  {
    // Any std::chrono::time_point column (microsecond_point, day_point, …) from
    // the model's `timestamp` value, milliseconds since the Unix epoch.
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, int64_t>)
        {
          // The model's `timestamp` value: milliseconds since the Unix epoch.
          const CppType tp(std::chrono::floor<typename CppType::duration>(std::chrono::milliseconds(v)));
          stmt.assignments.add(col = tp);
        }
      },
      val);
  }
  else
  {
    std::visit(
      [&](const auto& v)
      {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_integral_v<CppType> && std::is_same_v<T, int64_t>)
        {
          stmt.assignments.add(col = static_cast<CppType>(v));
        }
        else if constexpr (std::is_integral_v<CppType> && std::is_same_v<T, uint64_t>)
        {
          stmt.assignments.add(col = static_cast<CppType>(v));
        }
        else if constexpr (std::is_floating_point_v<CppType> && std::is_same_v<T, double>)
        {
          stmt.assignments.add(col = static_cast<CppType>(v));
        }
      },
      val);
  }
  return converted;
}

template<typename Col>
constexpr bool isIdColumn() noexcept
{
  return std::string_view{Col::_alias_t::_literal} == std::string_view{"id"};
}

template<typename Col>
constexpr bool isIntegralIdColumn() noexcept
{
  return isIdColumn<Col>() && (sqlpp::is_integral_t<Col>::value || sqlpp::is_unsigned_integral_t<Col>::value);
}

template<typename... Cols>
struct FindIdColumn
{
  using type = void;
};

template<typename Col, typename... Rest>
struct FindIdColumn<Col, Rest...>
{
  using type = std::conditional_t<isIdColumn<Col>(), Col, typename FindIdColumn<Rest...>::type>;
};

template<typename ColumnTuple>
struct IdColumnOf;

template<typename... Cols>
struct IdColumnOf<std::tuple<Cols...>>
{
  static constexpr bool exists   = (isIdColumn<Cols>() || ...);
  static constexpr bool integral = (isIntegralIdColumn<Cols>() || ...);
  using Column                   = typename FindIdColumn<Cols...>::type;
};

// The `id` column of a sqlpp11 table:
//   exists   — the table has a column named `id`
//   integral — `id` is an integer column
//   Column   — its sqlpp11 column type (void when there is none)
template<typename Table>
using IdColumn = IdColumnOf<typename Table::_column_tuple_t>;

/// Builds and runs the INSERT/UPDATE for a SqlppRowWriterBase through sqlpp11, which
/// throws on a database error: only executeSqlppWrite() calls it. The INSERT is
/// database-specific:
///   InsertPolicy::makeInsert(conn, table)          — an empty dynamic INSERT
///   InsertPolicy::insert<Table>(conn, stmt, writer) — runs it, returns the new row id
template<typename Connection, typename Table, typename InsertPolicy>
CommitResult runSqlppWrite(const SqlppRowWriterBase& writer, Connection& conn)
{
  const auto& fields = writer.fields();
  const Table table{};
  std::optional<std::string> error; // a field whose text isn't the column's number

  if (!writer.isUpdate())
  {
    auto stmt = InsertPolicy::makeInsert(conn, table);

    std::apply(
      [&](auto... cols)
      {
        (
          [&]
          {
            using Col     = decltype(cols);
            using ColSpec = typename Col::_spec_t;
            if constexpr (!sqlpp::must_not_insert_t<ColSpec>::value)
            {
              const char* colName = Col::_alias_t::_literal;
              const auto it       = fields.find(colName);
              if (it != fields.end())
              {
                using CppType = typename sqlpp::value_type_of<ColSpec>::_cpp_value_type;
                if (!addInsertAssignment<CppType>(stmt, cols, it->second))
                {
                  error = "Field '" + std::string(colName) + "' is not a number";
                }
              }
            }
          }(),
          ...);
      },
      typename Table::_column_tuple_t{});

    if (error)
    {
      return CommitResult{std::nullopt, error};
    }
    return CommitResult{InsertPolicy::template insert<Table>(conn, stmt, writer), std::nullopt};
  }

  auto stmt = sqlpp::dynamic_update(conn, table).dynamic_set().dynamic_where();

  std::apply(
    [&](auto... cols)
    {
      (
        [&]
        {
          using Col     = decltype(cols);
          using ColSpec = typename Col::_spec_t;
          if constexpr (!sqlpp::must_not_update_t<ColSpec>::value)
          {
            const char* colName = Col::_alias_t::_literal;
            const auto it       = fields.find(colName);
            if (it != fields.end())
            {
              using CppType = typename sqlpp::value_type_of<ColSpec>::_cpp_value_type;
              if (!addUpdateAssignment<CppType>(stmt, cols, it->second))
              {
                error = "Field '" + std::string(colName) + "' is not a number";
              }
            }
          }
        }(),
        ...);
    },
    typename Table::_column_tuple_t{});

  if constexpr (!IdColumn<Table>::exists)
  {
    return CommitResult{0, error}; // table has no 'id' column — nothing to update
  }
  else
  {
    std::apply(
      [&](auto... cols)
      {
        (
          [&]
          {
            using Col = decltype(cols);
            if constexpr (std::string_view{Col::_alias_t::_literal} == std::string_view{"id"})
            {
              stmt.where.add(cols == static_cast<uint64_t>(writer.updateId().value_or(0)));
            }
          }(),
          ...);
      },
      typename Table::_column_tuple_t{});

    if (error)
    {
      return CommitResult{std::nullopt, error};
    }
    conn(stmt);
    return CommitResult{static_cast<int64_t>(writer.updateId().value_or(0)), std::nullopt};
  }
}

/// The writer's commit: runSqlppWrite(), its exception turned into the error.
template<typename Connection, typename Table, typename InsertPolicy>
CommitResult executeSqlppWrite(const SqlppRowWriterBase& writer, Connection& conn) noexcept
{
  try // nothrow: sqlpp11
  {
    return runSqlppWrite<Connection, Table, InsertPolicy>(writer, conn);
  }
  catch (const std::exception& e)
  {
    return CommitResult{std::nullopt, std::string(writer.isUpdate() ? "UPDATE" : "INSERT") + " failed: " + e.what()};
  }
}

} // namespace detail

} // namespace boxpp

#endif // __has_include(<sqlpp11/insert.h>)
