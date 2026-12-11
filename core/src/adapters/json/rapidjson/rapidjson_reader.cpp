#include <limits>

#include <boxpp/adapters/adapter_registry.hpp>
#include <boxpp/adapters/json/rapidjson/rapidjson_reader.hpp>
#include <boxpp/validators/field/array_field_validator.hpp>
#include <rapidjson/error/en.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

namespace boxpp
{

namespace
{

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
// Auto-register RapidJSON reader for application/json MIME type
struct RapidJsonReaderRegistrar
{
  RapidJsonReaderRegistrar()
  {
    AdapterRegistry::instance().registerStringReader("application/json",
                                                     [](const std::string& data)
                                                     {
                                                       return std::make_unique<RapidJsonReader>(data);
                                                     });
  }
};

static RapidJsonReaderRegistrar rapidJsonReaderRegistrar;
#endif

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

std::string_view RapidJsonReader::getMimeType() const
{
  return "application/json";
}

RapidJsonReader::RapidJsonReader(const rapidjson::Value& value) : parsed_{true}, parseOk_{true}, parseError_{}, raw_{}
{
  doc_.CopyFrom(value, doc_.GetAllocator());
}

RapidJsonReader::RapidJsonReader(const std::string& jsonText) : parsed_{false}, parseOk_{true}, parseError_{}, raw_(jsonText)
{
}

const rapidjson::Value& RapidJsonReader::getDoc() const
{
  if (!parsed_)
  {
    doc_.Parse(raw_.c_str());

    if (doc_.HasParseError())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload at offset " + std::to_string(doc_.GetErrorOffset()) + ": " + rapidjson::GetParseError_En(doc_.GetParseError());
      doc_.SetObject();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }
  return doc_;
}

std::optional<std::string> RapidJsonReader::hasField(const std::string_view fieldName) const noexcept
{
  const auto& d = getDoc();

  if (!parseOk_)
  {
    return parseError_;
  }

  if (!d.IsObject())
  {
    return "JSON document is not an object";
  }

  if (!d.HasMember(fieldName.data()))
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::isNullField(const std::string_view fieldName) const noexcept
{
  if (auto err = hasField(fieldName))
  {
    return err;
  }

  const auto& field = getDoc()[fieldName.data()];
  if (!field.IsNull())
  {
    return "Field '" + std::string(fieldName) + "' is not null";
  }

  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::getInt8Field(const std::string_view fieldName, std::optional<int8_t>& value) const noexcept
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

std::optional<std::string> RapidJsonReader::getInt16Field(const std::string_view fieldName, std::optional<int16_t>& value) const noexcept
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

std::optional<std::string> RapidJsonReader::getInt32Field(const std::string_view fieldName, std::optional<int32_t>& value) const noexcept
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

std::optional<std::string> RapidJsonReader::getInt64Field(const std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  const auto& d = getDoc();
  if (!parseOk_)
  {
    return parseError_;
  }
  if (!d.IsObject())
  {
    return "JSON document is not an object";
  }
  // Field missing: set nullopt, return no error
  if (!d.HasMember(fieldName.data()))
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const auto& field = d[fieldName.data()];

  if (field.IsInt64())
  {
    value = field.GetInt64();
    return std::nullopt;
  }

  if (field.IsUint64())
  {
    const auto raw = field.GetUint64();
    if (raw > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
    {
      return "Field '" + std::string(fieldName) + "' value too large for int64";
    }
    value = static_cast<int64_t>(raw);
    return std::nullopt;
  }

  if (field.IsInt())
  {
    value = field.GetInt();
    return std::nullopt;
  }

  if (field.IsUint())
  {
    value = field.GetUint();
    return std::nullopt;
  }

  return "Field '" + std::string(fieldName) + "' is not an integer";
}

std::optional<std::string> RapidJsonReader::getUInt8Field(const std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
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

std::optional<std::string> RapidJsonReader::getUInt16Field(const std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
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

std::optional<std::string> RapidJsonReader::getUInt32Field(const std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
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

std::optional<std::string> RapidJsonReader::getUInt64Field(const std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  const auto& d = getDoc();
  if (!parseOk_)
  {
    return parseError_;
  }
  if (!d.IsObject())
  {
    return "JSON document is not an object";
  }
  // Field missing: set nullopt, return no error
  if (!d.HasMember(fieldName.data()))
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const auto& field = d[fieldName.data()];

  if (field.IsUint64())
  {
    value = field.GetUint64();
    return std::nullopt;
  }

  if (field.IsInt64())
  {
    const auto raw = field.GetInt64();
    if (raw < 0)
    {
      return "Field '" + std::string(fieldName) + "' has negative value, cannot convert to unsigned";
    }
    value = static_cast<uint64_t>(raw);
    return std::nullopt;
  }

  if (field.IsUint())
  {
    value = field.GetUint();
    return std::nullopt;
  }

  if (field.IsInt())
  {
    const auto raw = field.GetInt();
    if (raw < 0)
    {
      return "Field '" + std::string(fieldName) + "' has negative value, cannot convert to unsigned";
    }
    value = static_cast<uint64_t>(raw);
    return std::nullopt;
  }

  return "Field '" + std::string(fieldName) + "' is not an unsigned integer";
}

std::optional<std::string> RapidJsonReader::isStringField(const std::string_view fieldName) const noexcept
{
  if (auto err = hasField(fieldName))
  {
    return err;
  }

  const auto& field = getDoc()[fieldName.data()];
  if (!field.IsString())
  {
    return "Field '" + std::string(fieldName) + "' is not a string";
  }

  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::getStringField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  const auto& d = getDoc();
  if (!parseOk_)
  {
    return parseError_;
  }
  if (!d.IsObject())
  {
    return "JSON document is not an object";
  }
  // Field missing: set nullopt, return no error
  if (!d.HasMember(fieldName.data()))
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const auto& field = d[fieldName.data()];
  if (!field.IsString())
  {
    return "Field '" + std::string(fieldName) + "' is not a string";
  }

  value = field.GetString();
  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::isBoolField(const std::string_view fieldName) const noexcept
{
  if (auto err = hasField(fieldName))
  {
    return err;
  }

  const auto& field = getDoc()[fieldName.data()];
  if (!field.IsBool())
  {
    return "Field '" + std::string(fieldName) + "' is not a boolean";
  }

  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::getBoolField(const std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  const auto& d = getDoc();
  if (!parseOk_)
  {
    return parseError_;
  }
  if (!d.IsObject())
  {
    return "JSON document is not an object";
  }
  // Field missing: set nullopt, return no error
  if (!d.HasMember(fieldName.data()))
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const auto& field = d[fieldName.data()];
  if (!field.IsBool())
  {
    return "Field '" + std::string(fieldName) + "' is not a boolean";
  }

  value = field.GetBool();
  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::getF32Field(const std::string_view fieldName, std::optional<float>& value) const noexcept
{
  const auto& d = getDoc();
  if (!parseOk_)
  {
    return parseError_;
  }
  if (!d.IsObject())
  {
    return "JSON document is not an object";
  }
  // Field missing: set nullopt, return no error
  if (!d.HasMember(fieldName.data()))
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const auto& field = d[fieldName.data()];
  if (!field.IsNumber())
  {
    return "Field '" + std::string(fieldName) + "' is not a number";
  }

  value = field.GetFloat();
  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::getF64Field(const std::string_view fieldName, std::optional<double>& value) const noexcept
{
  const auto& d = getDoc();
  if (!parseOk_)
  {
    return parseError_;
  }
  if (!d.IsObject())
  {
    return "JSON document is not an object";
  }
  // Field missing: set nullopt, return no error
  if (!d.HasMember(fieldName.data()))
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const auto& field = d[fieldName.data()];
  if (!field.IsNumber())
  {
    return "Field '" + std::string(fieldName) + "' is not a number";
  }

  value = field.GetDouble();
  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::isArrayField(const std::string_view fieldName) const noexcept
{
  if (auto err = hasField(fieldName))
  {
    return err;
  }

  const auto& field = getDoc()[fieldName.data()];
  if (!field.IsArray())
  {
    return "Field '" + std::string(fieldName) + "' is not an array";
  }

  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::getArrayFieldSize(const std::string_view fieldName, std::uint64_t& size) const noexcept
{
  if (auto err = isArrayField(fieldName))
  {
    return err;
  }

  const auto& field = getDoc()[fieldName.data()];
  size              = field.Size();
  return std::nullopt;
}

std::unique_ptr<IDataReader> RapidJsonReader::getArrayFieldElement(const std::string_view fieldName, const std::uint64_t index) const noexcept
{
  if (const auto err = isArrayField(fieldName))
  {
    return nullptr;
  }

  const auto& field = getDoc()[fieldName.data()];
  if (index >= field.Size())
  {
    return nullptr;
  }

  const auto& element = field[static_cast<rapidjson::SizeType>(index)];
  if (element.IsObject() || element.IsArray())
  {
    return std::make_unique<RapidJsonReader>(element);
  }
  // A scalar element is read as the field detail::kArrayElementFieldName of its reader
  // (scalar field validators read a named field), as NlohmannJsonReader does.
  rapidjson::Document wrapped(rapidjson::kObjectType);
  rapidjson::Value copy;
  copy.CopyFrom(element, wrapped.GetAllocator());
  wrapped.AddMember(rapidjson::StringRef(detail::kArrayElementFieldName), copy, wrapped.GetAllocator());
  return std::make_unique<RapidJsonReader>(wrapped);
}

std::optional<std::string> RapidJsonReader::isNestedObjectField(const std::string_view fieldName) const noexcept
{
  if (auto err = hasField(fieldName))
  {
    return err;
  }

  const auto& field = getDoc()[fieldName.data()];
  if (!field.IsObject())
  {
    return "Field '" + std::string(fieldName) + "' is not an object";
  }

  return std::nullopt;
}

std::unique_ptr<IDataReader> RapidJsonReader::getNestedObjectField(const std::string_view fieldName) const noexcept
{
  if (const auto err = isNestedObjectField(fieldName))
  {
    return nullptr;
  }

  const auto& field = getDoc()[fieldName.data()];
  return std::make_unique<RapidJsonReader>(field);
}

std::optional<std::string> RapidJsonReader::getRawJsonField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  const auto& d = getDoc();
  if (!parseOk_)
  {
    return parseError_;
  }
  if (!d.IsObject() || !d.HasMember(fieldName.data()))
  {
    value = std::nullopt;
    return std::nullopt;
  }
  const auto& field = d[fieldName.data()];
  if (field.IsString())
  {
    value = std::string(field.GetString(), field.GetStringLength());
  }
  else
  {
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
    field.Accept(writer);
    value = buffer.GetString();
  }
  return std::nullopt;
}

} // namespace boxpp
