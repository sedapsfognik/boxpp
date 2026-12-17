#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/AdapterRegistry.hpp>
#include <boxpp/adapters/protobuf/ProtobufMessageWriter.hpp>
#include <google/protobuf/descriptor.h>
#include <google/protobuf/message.h>
#include <google/protobuf/reflection.h>

#include <string_view>

namespace boxpp
{

namespace
{

// Registers the protobuf writer during static initialisation.
bool registerProtobufWriter() noexcept
{
  AdapterRegistry::instance().registerProtobufWriter("application/x-protobuf",
                                                     [](google::protobuf::Message& message)
                                                     {
                                                       return std::make_unique<ProtobufMessageWriter>(message);
                                                     });

  return true;
}

[[maybe_unused]] const bool protobufWriterRegistered = registerProtobufWriter();

} // namespace

namespace
{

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

} // namespace

ProtobufMessageWriter::ProtobufMessageWriter(google::protobuf::Message& message) noexcept
  : message_(message)
  , descriptor_(message.GetDescriptor())
  , reflection_(message.GetReflection())
{
}

std::string_view ProtobufMessageWriter::getMimeType() const noexcept
{
  return "application/x-protobuf";
}

CommitResult ProtobufMessageWriter::commit() noexcept
{
  return {};
}

ProtobufMessageWriter::ResolvedField ProtobufMessageWriter::resolveField(const std::string_view fieldPath) const noexcept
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

    google::protobuf::Message* subMessage = resolved.reflection->MutableMessage(resolved.message, field);
    if (!subMessage)
    {
      resolved.field = nullptr;
      return resolved;
    }

    resolved.message    = subMessage;
    resolved.descriptor = subMessage->GetDescriptor();
    resolved.reflection = subMessage->GetReflection();

    remaining = slice(remaining, dotPosition + 1);
    if (remaining.empty())
    {
      resolved.field = nullptr;
      return resolved;
    }
  }
}

std::optional<std::string> ProtobufMessageWriter::setInt8Field(const std::string_view fieldName, const int8_t value) noexcept
{
  return setSignedIntegralField(fieldName, static_cast<int64_t>(value));
}

std::optional<std::string> ProtobufMessageWriter::setInt16Field(const std::string_view fieldName, const int16_t value) noexcept
{
  return setSignedIntegralField(fieldName, static_cast<int64_t>(value));
}

std::optional<std::string> ProtobufMessageWriter::setInt32Field(const std::string_view fieldName, const int32_t value) noexcept
{
  return setSignedIntegralField(fieldName, static_cast<int64_t>(value));
}

std::optional<std::string> ProtobufMessageWriter::setInt64Field(const std::string_view fieldName, const int64_t value) noexcept
{
  return setSignedIntegralField(fieldName, value);
}

std::optional<std::string> ProtobufMessageWriter::setUInt8Field(const std::string_view fieldName, const uint8_t value) noexcept
{
  return setUnsignedIntegralField(fieldName, static_cast<uint64_t>(value));
}

std::optional<std::string> ProtobufMessageWriter::setUInt16Field(const std::string_view fieldName, const uint16_t value) noexcept
{
  return setUnsignedIntegralField(fieldName, static_cast<uint64_t>(value));
}

std::optional<std::string> ProtobufMessageWriter::setUInt32Field(const std::string_view fieldName, const uint32_t value) noexcept
{
  return setUnsignedIntegralField(fieldName, static_cast<uint64_t>(value));
}

std::optional<std::string> ProtobufMessageWriter::setUInt64Field(const std::string_view fieldName, const uint64_t value) noexcept
{
  return setUnsignedIntegralField(fieldName, value);
}

std::optional<std::string> ProtobufMessageWriter::setStringField(const std::string_view fieldName, const std::string& value) noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  if (!field || !resolved.reflection || !resolved.message || field->is_repeated() || field->cpp_type() != google::protobuf::FieldDescriptor::CPPTYPE_STRING)
  {
    return "Field '" + std::string(fieldName) + "' is not a valid string field";
  }

  resolved.reflection->SetString(resolved.message, field, value);
  return std::nullopt;
}

std::optional<std::string> ProtobufMessageWriter::setBoolField(const std::string_view fieldName, const bool value) noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  if (!field || !resolved.reflection || !resolved.message || field->is_repeated() || field->cpp_type() != google::protobuf::FieldDescriptor::CPPTYPE_BOOL)
  {
    return "Field '" + std::string(fieldName) + "' is not a valid bool field";
  }

  resolved.reflection->SetBool(resolved.message, field, value);
  return std::nullopt;
}

std::optional<std::string> ProtobufMessageWriter::setF32Field(const std::string_view fieldName, const float value) noexcept
{
  return setFloatingField(fieldName, static_cast<double>(value));
}

std::optional<std::string> ProtobufMessageWriter::setF64Field(const std::string_view fieldName, const double value) noexcept
{
  return setFloatingField(fieldName, value);
}

std::optional<std::string> ProtobufMessageWriter::setSignedIntegralField(const std::string_view fieldName, const int64_t value) noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  if (!field || !resolved.reflection || !resolved.message || field->is_repeated() || !fieldIsInteger(field))
  {
    return "Field ' + fieldName + \"' is not a valid integer field";
  }

  switch (field->cpp_type())
  {
    case google::protobuf::FieldDescriptor::CPPTYPE_INT32:
      if (value < static_cast<int64_t>(std::numeric_limits<int32_t>::min()) || value > static_cast<int64_t>(std::numeric_limits<int32_t>::max()))
      {
        return "Value out of range for int32 field \'" + std::string(fieldName) + "\'";
      }

      resolved.reflection->SetInt32(resolved.message, field, static_cast<int32_t>(value));
      break;
    case google::protobuf::FieldDescriptor::CPPTYPE_INT64:
      resolved.reflection->SetInt64(resolved.message, field, value);
      break;
    case google::protobuf::FieldDescriptor::CPPTYPE_UINT32:
      if (value < 0 || value > static_cast<int64_t>(std::numeric_limits<uint32_t>::max()))
      {
        return "Value out of range for uint32 field \'" + std::string(fieldName) + "\'";
      }

      resolved.reflection->SetUInt32(resolved.message, field, static_cast<uint32_t>(value));
      break;
    case google::protobuf::FieldDescriptor::CPPTYPE_UINT64:
      if (value < 0)
      {
        return "Negative value for uint64 field \'" + std::string(fieldName) + "\'";
      }

      resolved.reflection->SetUInt64(resolved.message, field, static_cast<uint64_t>(value));
      break;
    case google::protobuf::FieldDescriptor::CPPTYPE_ENUM:
    {
      const google::protobuf::EnumDescriptor* enumType = field->enum_type();
      if (!enumType)
      {
        return "No enum descriptor for field \'" + std::string(fieldName) + "\'";
      }

      const auto* enumValue = enumType->FindValueByNumber(static_cast<std::int32_t>(value)); // protobuf: int
      if (!enumValue)
      {
        return "Invalid enum value for field \'" + std::string(fieldName) + "\'";
      }

      resolved.reflection->SetEnum(resolved.message, field, enumValue);
      break;
    }
    default:
      break;
  }

  return std::nullopt;
}

std::optional<std::string> ProtobufMessageWriter::setUnsignedIntegralField(const std::string_view fieldName, const uint64_t value) noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  if (!field || !resolved.reflection || !resolved.message || field->is_repeated() || !fieldIsInteger(field))
  {
    return "Field ' + fieldName + \"' is not a valid integer field";
  }

  switch (field->cpp_type())
  {
    case google::protobuf::FieldDescriptor::CPPTYPE_UINT32:
      if (value > std::numeric_limits<uint32_t>::max())
      {
        return "Value out of range for uint32 field \'" + std::string(fieldName) + "\'";
      }

      resolved.reflection->SetUInt32(resolved.message, field, static_cast<uint32_t>(value));
      break;
    case google::protobuf::FieldDescriptor::CPPTYPE_UINT64:
      resolved.reflection->SetUInt64(resolved.message, field, value);
      break;
    case google::protobuf::FieldDescriptor::CPPTYPE_INT32:
      if (value > static_cast<uint64_t>(std::numeric_limits<int32_t>::max()))
      {
        return "Value out of range for int32 field \'" + std::string(fieldName) + "\'";
      }

      resolved.reflection->SetInt32(resolved.message, field, static_cast<int32_t>(value));
      break;
    case google::protobuf::FieldDescriptor::CPPTYPE_INT64:
      if (value > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
      {
        return "Value out of range for int64 field \'" + std::string(fieldName) + "\'";
      }

      resolved.reflection->SetInt64(resolved.message, field, static_cast<int64_t>(value));
      break;
    case google::protobuf::FieldDescriptor::CPPTYPE_ENUM:
    {
      const google::protobuf::EnumDescriptor* enumType = field->enum_type();
      if (!enumType)
      {
        return "No enum descriptor for field \'" + std::string(fieldName) + "\'";
      }

      if (value > static_cast<uint64_t>(std::numeric_limits<std::int32_t>::max()))
      {
        return "Enum value out of range for field \'" + std::string(fieldName) + "\'";
      }

      const auto* enumValue = enumType->FindValueByNumber(static_cast<std::int32_t>(value)); // protobuf: int
      if (!enumValue)
      {
        return "Invalid enum value for field \'" + std::string(fieldName) + "\'";
      }

      resolved.reflection->SetEnum(resolved.message, field, enumValue);
      break;
    }
    default:
      break;
  }

  return std::nullopt;
}

std::optional<std::string> ProtobufMessageWriter::setFloatingField(const std::string_view fieldName, const double value) noexcept
{
  const ResolvedField resolved                   = resolveField(fieldName);
  const google::protobuf::FieldDescriptor* field = resolved.field;
  if (!field || !resolved.reflection || !resolved.message || field->is_repeated() || !fieldIsFloating(field))
  {
    return "Field ' + fieldName + \"' is not a valid floating point field";
  }

  switch (field->cpp_type())
  {
    case google::protobuf::FieldDescriptor::CPPTYPE_FLOAT:
      if (value < -static_cast<double>(std::numeric_limits<float>::max()) || value > static_cast<double>(std::numeric_limits<float>::max()))
      {
        return "Value out of range for float field \'" + std::string(fieldName) + "\'";
      }

      resolved.reflection->SetFloat(resolved.message, field, static_cast<float>(value));
      break;
    case google::protobuf::FieldDescriptor::CPPTYPE_DOUBLE:
      resolved.reflection->SetDouble(resolved.message, field, value);
      break;
    default:
      break;
  }

  return std::nullopt;
}

std::optional<std::string> ProtobufMessageWriter::setRawJsonField(std::string_view /*fieldName*/, const std::string& /*jsonStr*/) noexcept
{
  return std::string{"setRawJsonField not supported by this writer"};
}

} // namespace boxpp
