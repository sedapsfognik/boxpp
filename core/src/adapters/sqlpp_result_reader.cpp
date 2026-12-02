#include <string>

#include <boxpp/adapters/sqlpp/sqlpp_result_reader.hpp>

namespace boxpp
{

std::string_view SqlppResultReader::getMimeType() const
{
  return "application/x-sqlpp-result";
}

std::optional<std::string> SqlppResultReader::hasField(std::string_view /*fieldName*/) const noexcept
{
  return std::nullopt;
}

std::optional<std::string> SqlppResultReader::isNullField(std::string_view fieldName) const noexcept
{
  return "Field '" + std::string(fieldName) + "' is not null";
}

static std::optional<std::string> scalarNotSupported(std::string_view fieldName)
{
  return "Field '" + std::string(fieldName) + "' not found";
}

std::optional<std::string> SqlppResultReader::getInt8Field(std::string_view fieldName, std::optional<int8_t>& value) const noexcept
{
  value = std::nullopt;
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::getInt16Field(std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  value = std::nullopt;
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::getInt32Field(std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  value = std::nullopt;
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::getInt64Field(std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  value = std::nullopt;
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::getUInt8Field(std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  value = std::nullopt;
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::getUInt16Field(std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  value = std::nullopt;
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::getUInt32Field(std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  value = std::nullopt;
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::getUInt64Field(std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  value = std::nullopt;
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::isStringField(std::string_view fieldName) const noexcept
{
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::getStringField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  value = std::nullopt;
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::isBoolField(std::string_view fieldName) const noexcept
{
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  value = std::nullopt;
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::getF32Field(std::string_view fieldName, std::optional<float>& value) const noexcept
{
  value = std::nullopt;
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::getF64Field(std::string_view fieldName, std::optional<double>& value) const noexcept
{
  value = std::nullopt;
  return scalarNotSupported(fieldName);
}

std::optional<std::string> SqlppResultReader::isArrayField(std::string_view /*fieldName*/) const noexcept
{
  return std::nullopt;
}

std::optional<std::string> SqlppResultReader::getArrayFieldSize(std::string_view /*fieldName*/, size_t& size) const noexcept
{
  size = rows_.size();
  return std::nullopt;
}

std::unique_ptr<IDataReader> SqlppResultReader::getArrayFieldElement(std::string_view /*fieldName*/, size_t index) const noexcept
{
  if (index < rows_.size())
  {
    return std::make_unique<SqlppRowReader>(rows_[index]);
  }
  return nullptr;
}

std::optional<std::string> SqlppResultReader::isNestedObjectField(std::string_view fieldName) const noexcept
{
  return "Field '" + std::string(fieldName) + "' is not a nested object";
}

std::unique_ptr<IDataReader> SqlppResultReader::getNestedObjectField(std::string_view fieldName) const noexcept
{
  (void)fieldName;
  return nullptr;
}

size_t SqlppResultReader::size() const noexcept
{
  return rows_.size();
}

std::optional<std::string> SqlppResultReader::getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return getStringField(fieldName, value);
}

} // namespace boxpp
