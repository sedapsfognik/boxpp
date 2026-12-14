#pragma once

#include <cstdint>
#include <exception>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <variant>

#include <boxpp/adapters/DataWriter.hpp>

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
class SqlppRowWriterBase : public DataWriter
{
public:
  /// A written field's value: every integer widened to 64 bits, both floats to double.
  using FieldValue = std::variant<int64_t, uint64_t, double, std::string, bool>;
  /// What commit() runs: the database-specific INSERT or UPDATE of the collected fields.
  using Executor = std::function<CommitResult(const SqlppRowWriterBase&)>;

  ~SqlppRowWriterBase() noexcept override = default;

  SqlppRowWriterBase(const SqlppRowWriterBase&)            = delete;
  SqlppRowWriterBase& operator=(const SqlppRowWriterBase&) = delete;

  void setExecutor(Executor executor) noexcept;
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

  /// What commit() returns when the database library threw `error` running the write:
  /// "INSERT failed: …" or "UPDATE failed: …".
  CommitResult failedWrite(const std::exception& error) const noexcept;

protected:
  /// Insert mode.
  SqlppRowWriterBase() noexcept = default;
  /// Update mode: UPDATE ... WHERE id = `id`.
  explicit SqlppRowWriterBase(uint64_t id) noexcept;

  SqlppRowWriterBase(SqlppRowWriterBase&& other) noexcept            = default;
  SqlppRowWriterBase& operator=(SqlppRowWriterBase&& other) noexcept = default;

private:
  bool isSkipped(std::string_view fieldName) const noexcept;

  std::optional<uint64_t> id_;
  Executor executor_;
  std::set<std::string, std::less<>> skipFields_;
  std::map<std::string, FieldValue, std::less<>> fields_;
};

} // namespace detail
} // namespace boxpp
