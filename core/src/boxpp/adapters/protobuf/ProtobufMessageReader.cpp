#include <cstdint>
#include <limits>
#include <optional>
#include <variant>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/AdapterRegistry.hpp>
#include <boxpp/adapters/protobuf/ProtobufMessageReader.hpp>
#include <boxpp/adapters/protobuf/detail/ProtobufScalarElementReader.hpp>
#include <google/protobuf/descriptor.h>
#include <google/protobuf/reflection.h>

#include <string_view>

namespace boxpp
{

namespace
{

// Registers the protobuf reader during static initialisation.
bool registerProtobufReader() noexcept
{
  AdapterRegistry::instance().registerProtobufReader("application/x-protobuf",
                                                     [](const google::protobuf::Message& message)
                                                     {
                                                       return std::make_unique<ProtobufMessageReader>(message);
                                                     });

  return true;
}

[[maybe_unused]] const bool protobufReaderRegistered = registerProtobufReader();

bool fieldIsInteger(const google::protobuf::FieldDescriptor* field) noexcept
{
  if (!field)
  {
    return false;
  }

  switch (field->cpp_type())
  {
    case google::protobuf::FieldDescriptor::CPPTYPE_INT32:
    case google::protobuf::FieldDescriptor::CPPTYPE_INT64:
    case google::protobuf::FieldDescriptor::CPPTYPE_UINT32:
    case google::protobuf::FieldDescriptor::CPPTYPE_UINT64:
    case google::protobuf::FieldDescriptor::CPPTYPE_ENUM:
      return true;
    default:
      return false;
  }
}

bool fieldIsFloating(const google::protobuf::FieldDescriptor* field) noexcept
{
  if (!field)
  {
    return false;
  }

  switch (field->cpp_type())
  {
    case google::protobuf::FieldDescriptor::CPPTYPE_FLOAT:
    case google::protobuf::FieldDescriptor::CPPTYPE_DOUBLE:
      return true;
    default:
      return false;
  }
}

template<typename T>
std::optional<std::string> narrowSigned(const int64_t raw, std::optional<T>& out) noexcept
{
  if (raw < static_cast<int64_t>(std::numeric_limits<T>::min()) || raw > static_cast<int64_t>(std::numeric_limits<T>::max()))
  {
    return "Value out of range for target type";
  }

  out = static_cast<T>(raw);
  return std::nullopt;
}

template<typename T>
std::optional<std::string> narrowUnsigned(const uint64_t raw, std::optional<T>& out) noexcept
{
  if (raw > static_cast<uint64_t>(std::numeric_limits<T>::max()))
  {
    return "Value out of range for target type";
  }

  out = static_cast<T>(raw);
  return std::nullopt;
}

} // namespace

std::string_view ProtobufMessageReader::getMimeType() const noexcept
{
  return "application/x-protobuf";
}

ProtobufMessageReader::ProtobufMessageReader(const google::protobuf::Message& message) noexcept
  : message_(message)
  , descriptor_(message.GetDescriptor())
  , reflection_(message.GetReflection())
{
}

ProtobufMessageReader::ResolvedField ProtobufMessageReader::resolveField(const std::string_view fieldPath) const noexcept
{
  ResolvedField resolved{&message_, descriptor_, reflection_, nullptr};
  if (!resolved.descriptor || !resolved.reflection)
  {
    return resolved;
  }

  std::string_view remaining(fieldPath);
  while (true)
  {
    const std::string_view::size_type dotPosition = remaining.find('.');
    const bool isLast                             = (dotPosition == std::string_view::npos);
    const std::string_view token                  = isLast ? remaining : slice(remaining, 0, dotPosition);
    if (token.empty())
    {
      resolved.field = nullptr;
      return resolved;
    }

    const std::string fieldName(token);
    const google::protobuf::FieldDescriptor* field = resolved.descriptor->FindFieldByName(fieldName);
    if (!field)
    {
      resolved.field = nullptr;
      return resolved;
    }

    if (isLast)
    {
      resolved.field = field;
      return resolved;
    }

    if (field->is_repeated() || field->cpp_type() != google::protobuf::FieldDescriptor::CPPTYPE_MESSAGE)
    {
      resolved.field = nullptr;
      return resolved;
    }

    if (!resolved.reflection->HasField(*resolved.message, field))
    {
      resolved.field = nullptr;
      return resolved;
    }

    const google::protobuf::Message& subMessage = resolved.reflection->GetMessage(*resolved.message, field);
    resolved.message                            = &subMessage;
    resolved.descriptor                         = subMessage.GetDescriptor();
    resolved.reflection                         = subMessage.GetReflection();

    remaining = slice(remaining, dotPosition + 1);
    if (remaining.empty())
    {
      resolved.field = nullptr;
      return resolved;
    }
  }
}

std::optional<std::string> ProtobufMessageReader::hasField(const std::string_view fieldName) const noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  if (!field || !resolved.reflection || !resolved.message)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  if (field->is_repeated())
  {
    if (resolved.reflection->FieldSize(*resolved.message, field) == 0)
    {
      return "Field '" + std::string(fieldName) + "' is empty";
    }

    return std::nullopt;
  }

  if (field->containing_oneof())
  {
    if (!resolved.reflection->HasOneof(*resolved.message, field->containing_oneof()))
    {
      return "Field '" + std::string(fieldName) + "' not set in oneof";
    }

    return std::nullopt;
  }

  if (!resolved.reflection->HasField(*resolved.message, field))
  {
    return "Field '" + std::string(fieldName) + "' not set";
  }

  return std::nullopt;
}

std::optional<std::string> ProtobufMessageReader::isNullField(const std::string_view fieldName) const noexcept
{
  // Protobuf proto2 does not have explicit null representation.
  // Fields are either present or absent (have default values).
  (void)fieldName;
  return "Protobuf does not support explicit null values";
}

std::optional<std::string> ProtobufMessageReader::getInt8Field(const std::string_view fieldName, std::optional<int8_t>& value) const noexcept
{
  std::optional<int64_t> raw;
  if (const std::optional<std::string> error = getInt64Field(fieldName, raw))
  {
    return error;
  }

  if (!raw.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return narrowSigned(*raw, value);
}

std::optional<std::string> ProtobufMessageReader::getInt16Field(const std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  std::optional<int64_t> raw;
  if (const std::optional<std::string> error = getInt64Field(fieldName, raw))
  {
    return error;
  }

  if (!raw.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return narrowSigned(*raw, value);
}

std::optional<std::string> ProtobufMessageReader::getInt32Field(const std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  std::optional<int64_t> raw;
  if (const std::optional<std::string> error = getInt64Field(fieldName, raw))
  {
    return error;
  }

  if (!raw.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return narrowSigned(*raw, value);
}

std::optional<std::string> ProtobufMessageReader::getInt64Field(const std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  // Field not found: set nullopt, return no error
  if (!field || !resolved.reflection || !resolved.message)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  // Check if field is set (for proto3 this matters for optionals)
  if (!field->is_repeated() && field->containing_oneof())
  {
    if (!resolved.reflection->HasOneof(*resolved.message, field->containing_oneof()))
    {
      value = std::nullopt;
      return std::nullopt;
    }
  }

  // Check field presence for proto2 optional / proto3 optional non-oneof fields
  if (!field->is_repeated() && !field->containing_oneof() && field->has_presence())
  {
    if (!resolved.reflection->HasField(*resolved.message, field))
    {
      value = std::nullopt;
      return std::nullopt;
    }
  }

  if (field->is_repeated() || !fieldIsInteger(field))
  {
    return "Field '" + std::string(fieldName) + "' is not an integer";
  }

  switch (field->cpp_type())
  {
    case google::protobuf::FieldDescriptor::CPPTYPE_INT32:
      value = static_cast<int64_t>(resolved.reflection->GetInt32(*resolved.message, field));
      return std::nullopt;
    case google::protobuf::FieldDescriptor::CPPTYPE_INT64:
      value = resolved.reflection->GetInt64(*resolved.message, field);
      return std::nullopt;
    case google::protobuf::FieldDescriptor::CPPTYPE_UINT32:
      value = static_cast<int64_t>(resolved.reflection->GetUInt32(*resolved.message, field));
      return std::nullopt;
    case google::protobuf::FieldDescriptor::CPPTYPE_UINT64:
    {
      const uint64_t raw = resolved.reflection->GetUInt64(*resolved.message, field);
      if (raw > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
      {
        return "Field '" + std::string(fieldName) + "' value too large for int64";
      }

      value = static_cast<int64_t>(raw);
      return std::nullopt;
    }
    case google::protobuf::FieldDescriptor::CPPTYPE_ENUM:
    {
      const google::protobuf::EnumValueDescriptor* enumValue = resolved.reflection->GetEnum(*resolved.message, field);
      if (!enumValue)
      {
        return "Field '" + std::string(fieldName) + "' enum value is null";
      }

      value = static_cast<int64_t>(enumValue->number());
      return std::nullopt;
    }
    default:
      return "Field '" + std::string(fieldName) + "' has incompatible type";
  }
}

std::optional<std::string> ProtobufMessageReader::getUInt64Field(const std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  // Field not found: set nullopt, return no error
  if (!field || !resolved.reflection || !resolved.message)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  // Check if field is set (for proto3 this matters for optionals)
  if (!field->is_repeated() && field->containing_oneof())
  {
    if (!resolved.reflection->HasOneof(*resolved.message, field->containing_oneof()))
    {
      value = std::nullopt;
      return std::nullopt;
    }
  }

  // Check field presence for proto2 optional / proto3 optional non-oneof fields
  if (!field->is_repeated() && !field->containing_oneof() && field->has_presence())
  {
    if (!resolved.reflection->HasField(*resolved.message, field))
    {
      value = std::nullopt;
      return std::nullopt;
    }
  }

  if (field->is_repeated() || !fieldIsInteger(field))
  {
    return "Field '" + std::string(fieldName) + "' is not an integer";
  }

  switch (field->cpp_type())
  {
    case google::protobuf::FieldDescriptor::CPPTYPE_UINT32:
      value = static_cast<uint64_t>(resolved.reflection->GetUInt32(*resolved.message, field));
      return std::nullopt;
    case google::protobuf::FieldDescriptor::CPPTYPE_UINT64:
      value = resolved.reflection->GetUInt64(*resolved.message, field);
      return std::nullopt;
    case google::protobuf::FieldDescriptor::CPPTYPE_INT32:
    {
      const int32_t raw = resolved.reflection->GetInt32(*resolved.message, field);
      if (raw < 0)
      {
        return "Field '" + std::string(fieldName) + "' has negative value, cannot convert to unsigned";
      }

      value = static_cast<uint64_t>(raw);
      return std::nullopt;
    }
    case google::protobuf::FieldDescriptor::CPPTYPE_INT64:
    {
      const int64_t raw = resolved.reflection->GetInt64(*resolved.message, field);
      if (raw < 0)
      {
        return "Field '" + std::string(fieldName) + "' has negative value, cannot convert to unsigned";
      }

      value = static_cast<uint64_t>(raw);
      return std::nullopt;
    }
    case google::protobuf::FieldDescriptor::CPPTYPE_ENUM:
    {
      const google::protobuf::EnumValueDescriptor* enumValue = resolved.reflection->GetEnum(*resolved.message, field);
      if (!enumValue)
      {
        return "Field '" + std::string(fieldName) + "' enum value is null";
      }

      const std::int32_t raw = enumValue->number();
      if (raw < 0)
      {
        return "Field '" + std::string(fieldName) + "' enum value is negative, cannot convert to unsigned";
      }

      value = static_cast<uint64_t>(raw);
      return std::nullopt;
    }
    default:
      return "Field '" + std::string(fieldName) + "' has incompatible type";
  }
}

std::optional<std::string> ProtobufMessageReader::getUInt8Field(const std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  std::optional<uint64_t> raw;
  if (const std::optional<std::string> error = getUInt64Field(fieldName, raw))
  {
    return error;
  }

  if (!raw.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return narrowUnsigned(*raw, value);
}

std::optional<std::string> ProtobufMessageReader::getUInt16Field(const std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  std::optional<uint64_t> raw;
  if (const std::optional<std::string> error = getUInt64Field(fieldName, raw))
  {
    return error;
  }

  if (!raw.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return narrowUnsigned(*raw, value);
}

std::optional<std::string> ProtobufMessageReader::getUInt32Field(const std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  std::optional<uint64_t> raw;
  if (const std::optional<std::string> error = getUInt64Field(fieldName, raw))
  {
    return error;
  }

  if (!raw.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return narrowUnsigned(*raw, value);
}

std::optional<std::string> ProtobufMessageReader::isStringField(const std::string_view fieldName) const noexcept
{
  const google::protobuf::FieldDescriptor* field = resolveField(fieldName).field;
  if (!field || field->is_repeated())
  {
    return "Field '" + std::string(fieldName) + "' not found or is repeated";
  }

  if (field->cpp_type() != google::protobuf::FieldDescriptor::CPPTYPE_STRING)
  {
    return "Field '" + std::string(fieldName) + "' is not a string";
  }

  return std::nullopt;
}

std::optional<std::string> ProtobufMessageReader::getStringField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  // Field not found: set nullopt, return no error
  if (!field || !resolved.reflection || !resolved.message)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  // Check if field is set (for proto3 this matters for optionals)
  if (!field->is_repeated() && field->containing_oneof())
  {
    if (!resolved.reflection->HasOneof(*resolved.message, field->containing_oneof()))
    {
      value = std::nullopt;
      return std::nullopt;
    }
  }

  // Check field presence for proto2 optional / proto3 optional non-oneof fields
  if (!field->is_repeated() && !field->containing_oneof() && field->has_presence())
  {
    if (!resolved.reflection->HasField(*resolved.message, field))
    {
      value = std::nullopt;
      return std::nullopt;
    }
  }

  if (field->is_repeated() || field->cpp_type() != google::protobuf::FieldDescriptor::CPPTYPE_STRING)
  {
    return "Field '" + std::string(fieldName) + "' is not a string";
  }

  value = resolved.reflection->GetString(*resolved.message, field);
  return std::nullopt;
}

std::optional<std::string> ProtobufMessageReader::isBoolField(const std::string_view fieldName) const noexcept
{
  const google::protobuf::FieldDescriptor* field = resolveField(fieldName).field;
  if (!field || field->is_repeated())
  {
    return "Field '" + std::string(fieldName) + "' not found or is repeated";
  }

  if (field->cpp_type() != google::protobuf::FieldDescriptor::CPPTYPE_BOOL)
  {
    return "Field '" + std::string(fieldName) + "' is not a boolean";
  }

  return std::nullopt;
}

std::optional<std::string> ProtobufMessageReader::getBoolField(const std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  // Field not found: set nullopt, return no error
  if (!field || !resolved.reflection || !resolved.message)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  // Check if field is set (for proto3 this matters for optionals)
  if (!field->is_repeated() && field->containing_oneof())
  {
    if (!resolved.reflection->HasOneof(*resolved.message, field->containing_oneof()))
    {
      value = std::nullopt;
      return std::nullopt;
    }
  }

  // Check field presence for proto2 optional / proto3 optional non-oneof fields
  if (!field->is_repeated() && !field->containing_oneof() && field->has_presence())
  {
    if (!resolved.reflection->HasField(*resolved.message, field))
    {
      value = std::nullopt;
      return std::nullopt;
    }
  }

  if (field->is_repeated() || field->cpp_type() != google::protobuf::FieldDescriptor::CPPTYPE_BOOL)
  {
    return "Field '" + std::string(fieldName) + "' is not a boolean";
  }

  value = resolved.reflection->GetBool(*resolved.message, field);
  return std::nullopt;
}

std::optional<std::string> ProtobufMessageReader::getF64Field(const std::string_view fieldName, std::optional<double>& value) const noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  // Field not found: set nullopt, return no error
  if (!field || !resolved.reflection || !resolved.message)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  // Check if field is set (for proto3 this matters for optionals)
  if (!field->is_repeated() && field->containing_oneof())
  {
    if (!resolved.reflection->HasOneof(*resolved.message, field->containing_oneof()))
    {
      value = std::nullopt;
      return std::nullopt;
    }
  }

  // Check field presence for proto2 optional / proto3 optional non-oneof fields
  if (!field->is_repeated() && !field->containing_oneof() && field->has_presence())
  {
    if (!resolved.reflection->HasField(*resolved.message, field))
    {
      value = std::nullopt;
      return std::nullopt;
    }
  }

  if (field->is_repeated() || !fieldIsFloating(field))
  {
    return "Field '" + std::string(fieldName) + "' is not a floating-point type";
  }

  switch (field->cpp_type())
  {
    case google::protobuf::FieldDescriptor::CPPTYPE_FLOAT:
      value = static_cast<double>(resolved.reflection->GetFloat(*resolved.message, field));
      return std::nullopt;
    case google::protobuf::FieldDescriptor::CPPTYPE_DOUBLE:
      value = resolved.reflection->GetDouble(*resolved.message, field);
      return std::nullopt;
    default:
      return "Field '" + std::string(fieldName) + "' has incompatible type";
  }
}

std::optional<std::string> ProtobufMessageReader::getF32Field(const std::string_view fieldName, std::optional<float>& value) const noexcept
{
  std::optional<double> asDouble;
  if (const std::optional<std::string> error = getF64Field(fieldName, asDouble))
  {
    return error;
  }

  if (!asDouble.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  if (*asDouble < -static_cast<double>(std::numeric_limits<float>::max()) || *asDouble > static_cast<double>(std::numeric_limits<float>::max()))
  {
    return "Field '" + std::string(fieldName) + "' value out of range for float";
  }

  value = static_cast<float>(*asDouble);
  return std::nullopt;
}

std::optional<std::string> ProtobufMessageReader::isArrayField(const std::string_view fieldName) const noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  if (!field || !resolved.reflection || !resolved.message)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  if (!field->is_repeated())
  {
    return "Field '" + std::string(fieldName) + "' is not an array";
  }

  // For now, we only report that a repeated field exists; element-level
  // access is not supported yet.
  if (resolved.reflection->FieldSize(*resolved.message, field) == 0)
  {
    return "Field '" + std::string(fieldName) + "' is an empty array";
  }

  return std::nullopt;
}

std::optional<std::string> ProtobufMessageReader::getArrayFieldSize(const std::string_view fieldName, std::uint64_t& size) const noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  if (!field || !resolved.reflection || !resolved.message || !field->is_repeated())
  {
    return "Field '" + std::string(fieldName) + "' not found or not an array";
  }

  size = static_cast<std::uint64_t>(resolved.reflection->FieldSize(*resolved.message, field));
  return std::nullopt;
}

std::optional<std::string> ProtobufMessageReader::isNestedObjectField(const std::string_view fieldName) const noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  if (!field)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  using FD = google::protobuf::FieldDescriptor;
  if (field->is_repeated())
  {
    return "Field '" + std::string(fieldName) + "' is repeated, not a nested object";
  }

  if (field->cpp_type() != FD::CPPTYPE_MESSAGE)
  {
    return "Field '" + std::string(fieldName) + "' is not a message type";
  }

  return std::nullopt;
}

std::unique_ptr<DataReader> ProtobufMessageReader::getArrayFieldElement(const std::string_view fieldName, const std::uint64_t index) const noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  if (!field || !resolved.reflection || !resolved.message || !field->is_repeated())
  {
    return nullptr;
  }

  const std::int32_t sz = resolved.reflection->FieldSize(*resolved.message, field); // protobuf: int
  if (index >= static_cast<std::uint64_t>(sz))
  {
    return nullptr;
  }

  using FD               = google::protobuf::FieldDescriptor;
  const std::int32_t idx = static_cast<std::int32_t>(index); // protobuf: int

  switch (field->cpp_type())
  {
    case FD::CPPTYPE_MESSAGE:
    {
      const google::protobuf::Message& elemMessage = resolved.reflection->GetRepeatedMessage(*resolved.message, field, idx);
      return std::make_unique<ProtobufMessageReader>(elemMessage);
    }
    case FD::CPPTYPE_STRING:
    {
      std::string str = resolved.reflection->GetRepeatedString(*resolved.message, field, idx);
      return std::make_unique<detail::ProtobufScalarElementReader>(detail::ProtobufScalarElementReader::ScalarValue{std::move(str)});
    }
    case FD::CPPTYPE_INT32:
    {
      const int32_t v = resolved.reflection->GetRepeatedInt32(*resolved.message, field, idx);
      return std::make_unique<detail::ProtobufScalarElementReader>(detail::ProtobufScalarElementReader::ScalarValue{v});
    }
    case FD::CPPTYPE_INT64:
    {
      const int64_t v = resolved.reflection->GetRepeatedInt64(*resolved.message, field, idx);
      return std::make_unique<detail::ProtobufScalarElementReader>(detail::ProtobufScalarElementReader::ScalarValue{v});
    }
    case FD::CPPTYPE_UINT32:
    {
      const uint32_t v = resolved.reflection->GetRepeatedUInt32(*resolved.message, field, idx);
      return std::make_unique<detail::ProtobufScalarElementReader>(detail::ProtobufScalarElementReader::ScalarValue{v});
    }
    case FD::CPPTYPE_UINT64:
    {
      const uint64_t v = resolved.reflection->GetRepeatedUInt64(*resolved.message, field, idx);
      return std::make_unique<detail::ProtobufScalarElementReader>(detail::ProtobufScalarElementReader::ScalarValue{v});
    }
    case FD::CPPTYPE_FLOAT:
    {
      const float v = resolved.reflection->GetRepeatedFloat(*resolved.message, field, idx);
      return std::make_unique<detail::ProtobufScalarElementReader>(detail::ProtobufScalarElementReader::ScalarValue{v});
    }
    case FD::CPPTYPE_DOUBLE:
    {
      const double v = resolved.reflection->GetRepeatedDouble(*resolved.message, field, idx);
      return std::make_unique<detail::ProtobufScalarElementReader>(detail::ProtobufScalarElementReader::ScalarValue{v});
    }
    case FD::CPPTYPE_BOOL:
    {
      const bool v = resolved.reflection->GetRepeatedBool(*resolved.message, field, idx);
      return std::make_unique<detail::ProtobufScalarElementReader>(detail::ProtobufScalarElementReader::ScalarValue{v});
    }
    case FD::CPPTYPE_ENUM:
    {
      const int32_t v = resolved.reflection->GetRepeatedEnumValue(*resolved.message, field, idx);
      return std::make_unique<detail::ProtobufScalarElementReader>(detail::ProtobufScalarElementReader::ScalarValue{v});
    }
    default:
      return nullptr;
  }
}

std::unique_ptr<DataReader> ProtobufMessageReader::getNestedObjectField(const std::string_view fieldName) const noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  if (!field || !resolved.reflection || !resolved.message)
  {
    return nullptr;
  }

  using FD = google::protobuf::FieldDescriptor;
  if (field->is_repeated() || field->cpp_type() != FD::CPPTYPE_MESSAGE)
  {
    return nullptr;
  }

  if (field->containing_oneof())
  {
    if (!resolved.reflection->HasOneof(*resolved.message, field->containing_oneof()))
    {
      return nullptr;
    }
  }
  else if (!resolved.reflection->HasField(*resolved.message, field))
  {
    return nullptr;
  }

  const google::protobuf::Message& subMessage = resolved.reflection->GetMessage(*resolved.message, field);
  return std::make_unique<ProtobufMessageReader>(subMessage);
}

std::optional<std::string> ProtobufMessageReader::getRawJsonField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return getStringField(fieldName, value);
}

} // namespace boxpp
