#include <boxpp/adapters/protobuf/detail/ProtobufScalarElementReader.hpp>

namespace boxpp::detail
{

namespace
{

// The one field an element has (the name ArrayFieldValidator reads it by).
constexpr std::string_view kValueFieldName = "value";

} // namespace

template<typename T>
std::optional<std::string> ProtobufScalarElementReader::getIntegerField(std::string_view fieldName, std::optional<T>& value) const noexcept
{
  if (fieldName != kValueFieldName)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  // Try to extract and convert from any integer type in the variant
  if (const auto* number = std::get_if<int32_t>(&value_))
  {
    value = static_cast<T>(*number);
    return std::nullopt;
  }

  if (const auto* number = std::get_if<int64_t>(&value_))
  {
    value = static_cast<T>(*number);
    return std::nullopt;
  }

  if (const auto* number = std::get_if<uint32_t>(&value_))
  {
    value = static_cast<T>(*number);
    return std::nullopt;
  }

  if (const auto* number = std::get_if<uint64_t>(&value_))
  {
    value = static_cast<T>(*number);
    return std::nullopt;
  }

  return "Field is not an integer";
}

ProtobufScalarElementReader::ProtobufScalarElementReader(ScalarValue value) noexcept : value_(std::move(value))
{
}

std::string_view ProtobufScalarElementReader::getMimeType() const noexcept
{
  return "application/x-protobuf";
}

std::optional<std::string> ProtobufScalarElementReader::hasField(std::string_view fieldName) const noexcept
{
  if (fieldName == kValueFieldName && !std::holds_alternative<std::monostate>(value_))
  {
    return std::nullopt;
  }

  return "Field '" + std::string(fieldName) + "' not found";
}

std::optional<std::string> ProtobufScalarElementReader::isNullField(std::string_view) const noexcept
{
  return "Field is not null";
}

std::optional<std::string> ProtobufScalarElementReader::getInt8Field(std::string_view fieldName, std::optional<int8_t>& value) const noexcept
{
  return getIntegerField<int8_t>(fieldName, value);
}

std::optional<std::string> ProtobufScalarElementReader::getInt16Field(std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  return getIntegerField<int16_t>(fieldName, value);
}

std::optional<std::string> ProtobufScalarElementReader::getInt32Field(std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  return getIntegerField<int32_t>(fieldName, value);
}

std::optional<std::string> ProtobufScalarElementReader::getInt64Field(std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  return getIntegerField<int64_t>(fieldName, value);
}

std::optional<std::string> ProtobufScalarElementReader::getUInt8Field(std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  return getIntegerField<uint8_t>(fieldName, value);
}

std::optional<std::string> ProtobufScalarElementReader::getUInt16Field(std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  return getIntegerField<uint16_t>(fieldName, value);
}

std::optional<std::string> ProtobufScalarElementReader::getUInt32Field(std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  return getIntegerField<uint32_t>(fieldName, value);
}

std::optional<std::string> ProtobufScalarElementReader::getUInt64Field(std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  return getIntegerField<uint64_t>(fieldName, value);
}

std::optional<std::string> ProtobufScalarElementReader::isStringField(std::string_view fieldName) const noexcept
{
  if (fieldName != kValueFieldName)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  if (!std::holds_alternative<std::string>(value_))
  {
    return "Field is not a string";
  }

  return std::nullopt;
}

std::optional<std::string> ProtobufScalarElementReader::getStringField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  if (fieldName != kValueFieldName)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  if (const auto* text = std::get_if<std::string>(&value_))
  {
    value = *text;
    return std::nullopt;
  }

  return "Field is not a string";
}

std::optional<std::string> ProtobufScalarElementReader::isBoolField(std::string_view fieldName) const noexcept
{
  if (fieldName != kValueFieldName)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  if (!std::holds_alternative<bool>(value_))
  {
    return "Field is not a boolean";
  }

  return std::nullopt;
}

std::optional<std::string> ProtobufScalarElementReader::getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  if (fieldName != kValueFieldName)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  if (const auto* flag = std::get_if<bool>(&value_))
  {
    value = *flag;
    return std::nullopt;
  }

  return "Field is not a boolean";
}

std::optional<std::string> ProtobufScalarElementReader::getF32Field(std::string_view fieldName, std::optional<float>& value) const noexcept
{
  if (fieldName != kValueFieldName)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  if (const auto* singlePrecision = std::get_if<float>(&value_))
  {
    value = *singlePrecision;
    return std::nullopt;
  }

  if (const auto* doublePrecision = std::get_if<double>(&value_))
  {
    value = static_cast<float>(*doublePrecision);
    return std::nullopt;
  }

  return "Field is not a float";
}

std::optional<std::string> ProtobufScalarElementReader::getF64Field(std::string_view fieldName, std::optional<double>& value) const noexcept
{
  if (fieldName != kValueFieldName)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  if (const auto* doublePrecision = std::get_if<double>(&value_))
  {
    value = *doublePrecision;
    return std::nullopt;
  }

  if (const auto* singlePrecision = std::get_if<float>(&value_))
  {
    value = static_cast<double>(*singlePrecision);
    return std::nullopt;
  }

  return "Field is not a double";
}

std::optional<std::string> ProtobufScalarElementReader::isArrayField(std::string_view) const noexcept
{
  return "Scalar element has no array fields";
}

std::optional<std::string> ProtobufScalarElementReader::getArrayFieldSize(std::string_view, std::uint64_t&) const noexcept
{
  return "Scalar element has no array fields";
}

std::unique_ptr<DataReader> ProtobufScalarElementReader::getArrayFieldElement(std::string_view, std::uint64_t) const noexcept
{
  return nullptr;
}

std::optional<std::string> ProtobufScalarElementReader::isNestedObjectField(std::string_view) const noexcept
{
  return "Scalar element has no nested object fields";
}

std::unique_ptr<DataReader> ProtobufScalarElementReader::getNestedObjectField(std::string_view) const noexcept
{
  return nullptr;
}

std::optional<std::string> ProtobufScalarElementReader::getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return getStringField(fieldName, value);
}

} // namespace boxpp::detail
