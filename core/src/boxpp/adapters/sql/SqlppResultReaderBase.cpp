#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/sql/MysqlSqlppRowReader.hpp>
#include <boxpp/adapters/sql/PostgresSqlppRowReader.hpp>
#include <boxpp/adapters/sql/SqlppResultReaderBase.hpp>

namespace boxpp::detail
{

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::notFound(std::string_view fieldName) noexcept
{
  return "Field '" + std::string(fieldName) + "' not found";
}

template<typename RowReader>
template<typename T>
std::optional<std::string> SqlppResultReaderBase<RowReader>::noScalar(std::string_view fieldName, std::optional<T>& value) noexcept
{
  value = std::nullopt;
  return notFound(fieldName);
}

template<typename RowReader>
SqlppResultReaderBase<RowReader>::~SqlppResultReaderBase() noexcept = default;

template<typename RowReader>
SqlppResultReaderBase<RowReader>::SqlppResultReaderBase(const SqlppResultReaderBase& other) = default;

template<typename RowReader>
SqlppResultReaderBase<RowReader>& SqlppResultReaderBase<RowReader>::operator=(const SqlppResultReaderBase& other) = default;

template<typename RowReader>
SqlppResultReaderBase<RowReader>::SqlppResultReaderBase(SqlppResultReaderBase&& other) noexcept = default;

template<typename RowReader>
SqlppResultReaderBase<RowReader>& SqlppResultReaderBase<RowReader>::operator=(SqlppResultReaderBase&& other) noexcept = default;

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::hasField(std::string_view /*fieldName*/) const noexcept
{
  return std::nullopt;
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::isNullField(std::string_view fieldName) const noexcept
{
  return "Field '" + std::string(fieldName) + "' is not null";
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getInt8Field(std::string_view fieldName, std::optional<int8_t>& value) const noexcept
{
  return noScalar(fieldName, value);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getInt16Field(std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  return noScalar(fieldName, value);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getInt32Field(std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  return noScalar(fieldName, value);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getInt64Field(std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  return noScalar(fieldName, value);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getUInt8Field(std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  return noScalar(fieldName, value);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getUInt16Field(std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  return noScalar(fieldName, value);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getUInt32Field(std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  return noScalar(fieldName, value);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getUInt64Field(std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  return noScalar(fieldName, value);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::isStringField(std::string_view fieldName) const noexcept
{
  return notFound(fieldName);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getStringField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return noScalar(fieldName, value);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::isBoolField(std::string_view fieldName) const noexcept
{
  return notFound(fieldName);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  return noScalar(fieldName, value);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getF32Field(std::string_view fieldName, std::optional<float>& value) const noexcept
{
  return noScalar(fieldName, value);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getF64Field(std::string_view fieldName, std::optional<double>& value) const noexcept
{
  return noScalar(fieldName, value);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::isArrayField(std::string_view /*fieldName*/) const noexcept
{
  return std::nullopt;
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getArrayFieldSize(std::string_view /*fieldName*/, std::uint64_t& size) const noexcept
{
  size = rows_.size();
  return std::nullopt;
}

template<typename RowReader>
std::unique_ptr<IDataReader> SqlppResultReaderBase<RowReader>::getArrayFieldElement(std::string_view /*fieldName*/, std::uint64_t index) const noexcept
{
  const RowReader* const row = elementAt(rows_, index);
  return row == nullptr ? nullptr : std::make_unique<RowReader>(*row);
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::isNestedObjectField(std::string_view fieldName) const noexcept
{
  return "Field '" + std::string(fieldName) + "' is not a nested object";
}

template<typename RowReader>
std::unique_ptr<IDataReader> SqlppResultReaderBase<RowReader>::getNestedObjectField(std::string_view /*fieldName*/) const noexcept
{
  return nullptr;
}

template<typename RowReader>
std::optional<std::string> SqlppResultReaderBase<RowReader>::getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return getStringField(fieldName, value);
}

template<typename RowReader>
std::uint64_t SqlppResultReaderBase<RowReader>::size() const noexcept
{
  return rows_.size();
}

// The two databases' row readers: the only RowReaders there are.
template class SqlppResultReaderBase<MysqlSqlppRowReader>;
template class SqlppResultReaderBase<PostgresSqlppRowReader>;

} // namespace boxpp::detail
