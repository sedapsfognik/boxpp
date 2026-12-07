#include <cstdint>
#include <limits>
#include <optional>
#include <variant>

#include <boxpp/adapters/adapter_registry.hpp>
#include <boxpp/adapters/protobuf/protobuf_reader.hpp>
#include <google/protobuf/descriptor.h>
#include <google/protobuf/reflection.h>

#include <string_view>

namespace boxpp
{

namespace
{

// Field name used by ArrayFieldValidator to access scalar element values
static constexpr const char* kValueFieldName = "value";

// A reader that wraps a single scalar value from a repeated protobuf field.
// Exposes the value under the field name "value" for ArrayFieldValidator.
class ProtobufScalarElementReader : public IDataReader
{
public:
  using ScalarValue = std::variant<std::monostate, bool, int32_t, int64_t, uint32_t, uint64_t, float, double, std::string>;

  explicit ProtobufScalarElementReader(ScalarValue value) : value_(std::move(value))
  {
  }

  std::string_view getMimeType() const override
  {
    return "application/x-protobuf";
  }

  std::optional<std::string> hasField(std::string_view fieldName) const noexcept override
  {
    if (fieldName == kValueFieldName && !std::holds_alternative<std::monostate>(value_))
    {
      return std::nullopt;
    }
    return "Field '" + std::string(fieldName) + "' not found";
  }

  std::optional<std::string> isNullField(std::string_view) const noexcept override
  {
    return "Field is not null";
  }

  std::optional<std::string> getInt8Field(std::string_view fieldName, std::optional<int8_t>& value) const noexcept override
  {
    return getIntegerField<int8_t>(fieldName, value);
  }

  std::optional<std::string> getInt16Field(std::string_view fieldName, std::optional<int16_t>& value) const noexcept override
  {
    return getIntegerField<int16_t>(fieldName, value);
  }

  std::optional<std::string> getInt32Field(std::string_view fieldName, std::optional<int32_t>& value) const noexcept override
  {
    return getIntegerField<int32_t>(fieldName, value);
  }

  std::optional<std::string> getInt64Field(std::string_view fieldName, std::optional<int64_t>& value) const noexcept override
  {
    return getIntegerField<int64_t>(fieldName, value);
  }

  std::optional<std::string> getUInt8Field(std::string_view fieldName, std::optional<uint8_t>& value) const noexcept override
  {
    return getIntegerField<uint8_t>(fieldName, value);
  }

  std::optional<std::string> getUInt16Field(std::string_view fieldName, std::optional<uint16_t>& value) const noexcept override
  {
    return getIntegerField<uint16_t>(fieldName, value);
  }

  std::optional<std::string> getUInt32Field(std::string_view fieldName, std::optional<uint32_t>& value) const noexcept override
  {
    return getIntegerField<uint32_t>(fieldName, value);
  }

  std::optional<std::string> getUInt64Field(std::string_view fieldName, std::optional<uint64_t>& value) const noexcept override
  {
    return getIntegerField<uint64_t>(fieldName, value);
  }

  std::optional<std::string> isStringField(std::string_view fieldName) const noexcept override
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

  std::optional<std::string> getStringField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override
  {
    if (fieldName != kValueFieldName)
    {
      value = std::nullopt;
      return std::nullopt;
    }
    if (const auto* str = std::get_if<std::string>(&value_))
    {
      value = *str;
      return std::nullopt;
    }
    return "Field is not a string";
  }

  std::optional<std::string> isBoolField(std::string_view fieldName) const noexcept override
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

  std::optional<std::string> getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept override
  {
    if (fieldName != kValueFieldName)
    {
      value = std::nullopt;
      return std::nullopt;
    }
    if (const auto* b = std::get_if<bool>(&value_))
    {
      value = *b;
      return std::nullopt;
    }
    return "Field is not a boolean";
  }

  std::optional<std::string> getF32Field(std::string_view fieldName, std::optional<float>& value) const noexcept override
  {
    if (fieldName != kValueFieldName)
    {
      value = std::nullopt;
      return std::nullopt;
    }
    if (const auto* f = std::get_if<float>(&value_))
    {
      value = *f;
      return std::nullopt;
    }
    if (const auto* d = std::get_if<double>(&value_))
    {
      value = static_cast<float>(*d);
      return std::nullopt;
    }
    return "Field is not a float";
  }

  std::optional<std::string> getF64Field(std::string_view fieldName, std::optional<double>& value) const noexcept override
  {
    if (fieldName != kValueFieldName)
    {
      value = std::nullopt;
      return std::nullopt;
    }
    if (const auto* d = std::get_if<double>(&value_))
    {
      value = *d;
      return std::nullopt;
    }
    if (const auto* f = std::get_if<float>(&value_))
    {
      value = static_cast<double>(*f);
      return std::nullopt;
    }
    return "Field is not a double";
  }

  std::optional<std::string> isArrayField(std::string_view) const noexcept override
  {
    return "Scalar element has no array fields";
  }

  std::optional<std::string> getArrayFieldSize(std::string_view, std::uint64_t&) const noexcept override
  {
    return "Scalar element has no array fields";
  }

  std::unique_ptr<IDataReader> getArrayFieldElement(std::string_view, std::uint64_t) const noexcept override
  {
    return nullptr;
  }

  std::optional<std::string> isNestedObjectField(std::string_view) const noexcept override
  {
    return "Scalar element has no nested object fields";
  }

  std::unique_ptr<IDataReader> getNestedObjectField(std::string_view) const noexcept override
  {
    return nullptr;
  }

  std::optional<std::string> getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override
  {
    return getStringField(fieldName, value);
  }

private:
  template<typename T>
  std::optional<std::string> getIntegerField(std::string_view fieldName, std::optional<T>& value) const noexcept
  {
    if (fieldName != kValueFieldName)
    {
      value = std::nullopt;
      return std::nullopt;
    }

    // Try to extract and convert from any integer type in the variant
    if (const auto* v = std::get_if<int32_t>(&value_))
    {
      value = static_cast<T>(*v);
      return std::nullopt;
    }
    if (const auto* v = std::get_if<int64_t>(&value_))
    {
      value = static_cast<T>(*v);
      return std::nullopt;
    }
    if (const auto* v = std::get_if<uint32_t>(&value_))
    {
      value = static_cast<T>(*v);
      return std::nullopt;
    }
    if (const auto* v = std::get_if<uint64_t>(&value_))
    {
      value = static_cast<T>(*v);
      return std::nullopt;
    }
    return "Field is not an integer";
  }

  ScalarValue value_;
};

// Auto-register protobuf reader
struct ProtobufReaderRegistrar
{
  ProtobufReaderRegistrar()
  {
    AdapterRegistry::instance().registerProtobufReader("application/x-protobuf",
                                                       [](const google::protobuf::Message& message)
                                                       {
                                                         return std::make_unique<ProtobufMessageReader>(message);
                                                       });
  }
};

static ProtobufReaderRegistrar protobufReaderRegistrar;

bool fieldIsInteger(const google::protobuf::FieldDescriptor* field)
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

bool fieldIsFloating(const google::protobuf::FieldDescriptor* field)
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
std::optional<std::string> narrowSigned(const int64_t raw, std::optional<T>& out)
{
  if (raw < static_cast<int64_t>(std::numeric_limits<T>::min()) || raw > static_cast<int64_t>(std::numeric_limits<T>::max()))
  {
    return "Value out of range for target type";
  }
  out = static_cast<T>(raw);
  return std::nullopt;
}

template<typename T>
std::optional<std::string> narrowUnsigned(const uint64_t raw, std::optional<T>& out)
{
  if (raw > static_cast<uint64_t>(std::numeric_limits<T>::max()))
  {
    return "Value out of range for target type";
  }
  out = static_cast<T>(raw);
  return std::nullopt;
}

} // namespace

std::string_view ProtobufMessageReader::getMimeType() const
{
  return "application/x-protobuf";
}

ProtobufMessageReader::ProtobufMessageReader(const google::protobuf::Message& message)
  : message_(message)
  , descriptor_(message.GetDescriptor())
  , reflection_(message.GetReflection())
{
}

ProtobufMessageReader::ResolvedField ProtobufMessageReader::resolveField(const std::string_view fieldPath) const
{
  ResolvedField resolved{&message_, descriptor_, reflection_, nullptr};
  if (!resolved.descriptor || !resolved.reflection)
  {
    return resolved;
  }

  std::string_view remaining(fieldPath);
  while (true)
  {
    const auto dotPos            = remaining.find('.');
    const bool isLast            = (dotPos == std::string_view::npos);
    const std::string_view token = isLast ? remaining : remaining.substr(0, dotPos);
    if (token.empty())
    {
      resolved.field = nullptr;
      return resolved;
    }

    const std::string fieldName(token);
    const auto* field = resolved.descriptor->FindFieldByName(fieldName);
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

    remaining = remaining.substr(dotPos + 1);
    if (remaining.empty())
    {
      resolved.field = nullptr;
      return resolved;
    }
  }
}

std::optional<std::string> ProtobufMessageReader::hasField(const std::string_view fieldName) const noexcept
{
  try
  {
    const auto resolved = resolveField(fieldName);
    const auto* field   = resolved.field;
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
  catch (...)
  {
    return "Exception checking field '" + std::string(fieldName) + "'";
  }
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
  if (auto err = getInt64Field(fieldName, raw))
  {
    return err;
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
  if (auto err = getInt64Field(fieldName, raw))
  {
    return err;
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
  if (auto err = getInt64Field(fieldName, raw))
  {
    return err;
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
  try
  {
    const auto resolved = resolveField(fieldName);
    const auto* field   = resolved.field;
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
        const auto raw = resolved.reflection->GetUInt64(*resolved.message, field);
        if (raw > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
        {
          return "Field '" + std::string(fieldName) + "' value too large for int64";
        }
        value = static_cast<int64_t>(raw);
        return std::nullopt;
      }
      case google::protobuf::FieldDescriptor::CPPTYPE_ENUM:
      {
        const auto* enumValue = resolved.reflection->GetEnum(*resolved.message, field);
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
  catch (...)
  {
    return "Exception reading field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> ProtobufMessageReader::getUInt64Field(const std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  try
  {
    const auto resolved = resolveField(fieldName);
    const auto* field   = resolved.field;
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
        const auto raw = resolved.reflection->GetInt32(*resolved.message, field);
        if (raw < 0)
        {
          return "Field '" + std::string(fieldName) + "' has negative value, cannot convert to unsigned";
        }
        value = static_cast<uint64_t>(raw);
        return std::nullopt;
      }
      case google::protobuf::FieldDescriptor::CPPTYPE_INT64:
      {
        const auto raw = resolved.reflection->GetInt64(*resolved.message, field);
        if (raw < 0)
        {
          return "Field '" + std::string(fieldName) + "' has negative value, cannot convert to unsigned";
        }
        value = static_cast<uint64_t>(raw);
        return std::nullopt;
      }
      case google::protobuf::FieldDescriptor::CPPTYPE_ENUM:
      {
        const auto* enumValue = resolved.reflection->GetEnum(*resolved.message, field);
        if (!enumValue)
        {
          return "Field '" + std::string(fieldName) + "' enum value is null";
        }
        const auto raw = enumValue->number();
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
  catch (...)
  {
    return "Exception reading field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> ProtobufMessageReader::getUInt8Field(const std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  std::optional<uint64_t> raw;
  if (auto err = getUInt64Field(fieldName, raw))
  {
    return err;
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
  if (auto err = getUInt64Field(fieldName, raw))
  {
    return err;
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
  if (auto err = getUInt64Field(fieldName, raw))
  {
    return err;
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
  try
  {
    const auto* field = resolveField(fieldName).field;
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
  catch (...)
  {
    return "Exception checking field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> ProtobufMessageReader::getStringField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  try
  {
    const auto resolved = resolveField(fieldName);
    const auto* field   = resolved.field;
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
  catch (...)
  {
    return "Exception reading field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> ProtobufMessageReader::isBoolField(const std::string_view fieldName) const noexcept
{
  try
  {
    const auto* field = resolveField(fieldName).field;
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
  catch (...)
  {
    return "Exception checking field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> ProtobufMessageReader::getBoolField(const std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  try
  {
    const auto resolved = resolveField(fieldName);
    const auto* field   = resolved.field;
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
  catch (...)
  {
    return "Exception reading field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> ProtobufMessageReader::getF64Field(const std::string_view fieldName, std::optional<double>& value) const noexcept
{
  try
  {
    const auto resolved = resolveField(fieldName);
    const auto* field   = resolved.field;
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
  catch (...)
  {
    return "Exception reading field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> ProtobufMessageReader::getF32Field(const std::string_view fieldName, std::optional<float>& value) const noexcept
{
  std::optional<double> tmp;
  if (auto err = getF64Field(fieldName, tmp))
  {
    return err;
  }
  if (!tmp.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }
  if (*tmp < -static_cast<double>(std::numeric_limits<float>::max()) || *tmp > static_cast<double>(std::numeric_limits<float>::max()))
  {
    return "Field '" + std::string(fieldName) + "' value out of range for float";
  }
  value = static_cast<float>(*tmp);
  return std::nullopt;
}

std::optional<std::string> ProtobufMessageReader::isArrayField(const std::string_view fieldName) const noexcept
{
  try
  {
    const auto resolved = resolveField(fieldName);
    const auto* field   = resolved.field;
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
  catch (...)
  {
    return "Exception checking field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> ProtobufMessageReader::getArrayFieldSize(const std::string_view fieldName, std::uint64_t& size) const noexcept
{
  try
  {
    const auto resolved = resolveField(fieldName);
    const auto* field   = resolved.field;
    if (!field || !resolved.reflection || !resolved.message || !field->is_repeated())
    {
      return "Field '" + std::string(fieldName) + "' not found or not an array";
    }
    size = static_cast<std::uint64_t>(resolved.reflection->FieldSize(*resolved.message, field));
    return std::nullopt;
  }
  catch (...)
  {
    return "Exception reading field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> ProtobufMessageReader::isNestedObjectField(const std::string_view fieldName) const noexcept
{
  try
  {
    const auto resolved = resolveField(fieldName);
    const auto* field   = resolved.field;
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
  catch (...)
  {
    return "Exception checking field '" + std::string(fieldName) + "'";
  }
}

std::unique_ptr<IDataReader> ProtobufMessageReader::getArrayFieldElement(const std::string_view fieldName, const std::uint64_t index) const noexcept
{
  try
  {
    const auto resolved = resolveField(fieldName);
    const auto* field   = resolved.field;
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
        return std::make_unique<ProtobufScalarElementReader>(ProtobufScalarElementReader::ScalarValue{std::move(str)});
      }
      case FD::CPPTYPE_INT32:
      {
        const int32_t v = resolved.reflection->GetRepeatedInt32(*resolved.message, field, idx);
        return std::make_unique<ProtobufScalarElementReader>(ProtobufScalarElementReader::ScalarValue{v});
      }
      case FD::CPPTYPE_INT64:
      {
        const int64_t v = resolved.reflection->GetRepeatedInt64(*resolved.message, field, idx);
        return std::make_unique<ProtobufScalarElementReader>(ProtobufScalarElementReader::ScalarValue{v});
      }
      case FD::CPPTYPE_UINT32:
      {
        const uint32_t v = resolved.reflection->GetRepeatedUInt32(*resolved.message, field, idx);
        return std::make_unique<ProtobufScalarElementReader>(ProtobufScalarElementReader::ScalarValue{v});
      }
      case FD::CPPTYPE_UINT64:
      {
        const uint64_t v = resolved.reflection->GetRepeatedUInt64(*resolved.message, field, idx);
        return std::make_unique<ProtobufScalarElementReader>(ProtobufScalarElementReader::ScalarValue{v});
      }
      case FD::CPPTYPE_FLOAT:
      {
        const float v = resolved.reflection->GetRepeatedFloat(*resolved.message, field, idx);
        return std::make_unique<ProtobufScalarElementReader>(ProtobufScalarElementReader::ScalarValue{v});
      }
      case FD::CPPTYPE_DOUBLE:
      {
        const double v = resolved.reflection->GetRepeatedDouble(*resolved.message, field, idx);
        return std::make_unique<ProtobufScalarElementReader>(ProtobufScalarElementReader::ScalarValue{v});
      }
      case FD::CPPTYPE_BOOL:
      {
        const bool v = resolved.reflection->GetRepeatedBool(*resolved.message, field, idx);
        return std::make_unique<ProtobufScalarElementReader>(ProtobufScalarElementReader::ScalarValue{v});
      }
      case FD::CPPTYPE_ENUM:
      {
        const int32_t v = resolved.reflection->GetRepeatedEnumValue(*resolved.message, field, idx);
        return std::make_unique<ProtobufScalarElementReader>(ProtobufScalarElementReader::ScalarValue{v});
      }
      default:
        return nullptr;
    }
  }
  catch (...)
  {
    return nullptr;
  }
}

std::unique_ptr<IDataReader> ProtobufMessageReader::getNestedObjectField(const std::string_view fieldName) const noexcept
{
  try
  {
    const auto resolved = resolveField(fieldName);
    const auto* field   = resolved.field;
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
  catch (...)
  {
    return nullptr;
  }
}

std::optional<std::string> ProtobufMessageReader::getRawJsonField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return getStringField(fieldName, value);
}

} // namespace boxpp
