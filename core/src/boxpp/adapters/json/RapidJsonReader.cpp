#include <algorithm>
#include <limits>

#include <boxpp/adapters/AdapterRegistry.hpp>
#include <boxpp/adapters/detail/ArrayElementFieldName.hpp>
#include <boxpp/adapters/json/RapidJsonReader.hpp>
#include <boxpp/validators/field/ArrayFieldValidator.hpp>
#include <rapidjson/error/en.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

namespace boxpp
{

namespace
{

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
// Registers the RapidJSON reader for application/json MIME type during static initialisation.
bool registerRapidJsonReader() noexcept
{
  AdapterRegistry::instance().registerStringReader("application/json",
                                                   [](const std::string& data)
                                                   {
                                                     return std::make_unique<RapidJsonReader>(data);
                                                   });

  return true;
}

[[maybe_unused]] const bool rapidJsonReaderRegistered = registerRapidJsonReader();
#endif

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

std::string_view RapidJsonReader::getMimeType() const noexcept
{
  return "application/json";
}

RapidJsonReader::RapidJsonReader(const rapidjson::Value& value) noexcept : parsed_{true}, parseOk_{true}, parseError_{}, raw_{}
{
  doc_.CopyFrom(value, doc_.GetAllocator());
}

RapidJsonReader::RapidJsonReader(const std::string& jsonText) noexcept : parsed_{false}, parseOk_{true}, parseError_{}, raw_(jsonText)
{
}

const rapidjson::Value& RapidJsonReader::getDoc() const noexcept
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

const rapidjson::Value* RapidJsonReader::findField(const std::string_view fieldName) const noexcept
{
  const rapidjson::Value& document = getDoc();
  if (!parseOk_ || !document.IsObject())
  {
    return nullptr;
  }

  // The name by pointer and length: a std::string_view need not end with '\0'.
  const rapidjson::Value name(rapidjson::StringRef(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size())));
  const auto it = document.FindMember(name);
  return it == document.MemberEnd() ? nullptr : &it->value;
}

std::optional<std::string> RapidJsonReader::hasField(const std::string_view fieldName) const noexcept
{
  const rapidjson::Value& document = getDoc();

  if (!parseOk_)
  {
    return parseError_;
  }

  if (!document.IsObject())
  {
    return "JSON document is not an object";
  }

  if (findField(fieldName) == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::isNullField(const std::string_view fieldName) const noexcept
{
  if (const std::optional<std::string> error = hasField(fieldName))
  {
    return error;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const rapidjson::Value& field = *found;
  if (!field.IsNull())
  {
    return "Field '" + std::string(fieldName) + "' is not null";
  }

  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::getInt8Field(const std::string_view fieldName, std::optional<int8_t>& value) const noexcept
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

std::optional<std::string> RapidJsonReader::getInt16Field(const std::string_view fieldName, std::optional<int16_t>& value) const noexcept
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

std::optional<std::string> RapidJsonReader::getInt32Field(const std::string_view fieldName, std::optional<int32_t>& value) const noexcept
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

std::optional<std::string> RapidJsonReader::getInt64Field(const std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  const rapidjson::Value& document = getDoc();
  if (!parseOk_)
  {
    return parseError_;
  }

  if (!document.IsObject())
  {
    return "JSON document is not an object";
  }

  // Field missing: set nullopt, return no error
  if (findField(fieldName) == nullptr)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const rapidjson::Value& field = *found;

  if (field.IsInt64())
  {
    value = field.GetInt64();
    return std::nullopt;
  }

  if (field.IsUint64())
  {
    const uint64_t raw = field.GetUint64();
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

std::optional<std::string> RapidJsonReader::getUInt16Field(const std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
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

std::optional<std::string> RapidJsonReader::getUInt32Field(const std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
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

std::optional<std::string> RapidJsonReader::getUInt64Field(const std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  const rapidjson::Value& document = getDoc();
  if (!parseOk_)
  {
    return parseError_;
  }

  if (!document.IsObject())
  {
    return "JSON document is not an object";
  }

  // Field missing: set nullopt, return no error
  if (findField(fieldName) == nullptr)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const rapidjson::Value& field = *found;

  if (field.IsUint64())
  {
    value = field.GetUint64();
    return std::nullopt;
  }

  if (field.IsInt64())
  {
    const int64_t raw = field.GetInt64();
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
    const std::int32_t raw = field.GetInt();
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
  if (const std::optional<std::string> error = hasField(fieldName))
  {
    return error;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const rapidjson::Value& field = *found;
  if (!field.IsString())
  {
    return "Field '" + std::string(fieldName) + "' is not a string";
  }

  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::getStringField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  const rapidjson::Value& document = getDoc();
  if (!parseOk_)
  {
    return parseError_;
  }

  if (!document.IsObject())
  {
    return "JSON document is not an object";
  }

  // Field missing: set nullopt, return no error
  if (findField(fieldName) == nullptr)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const rapidjson::Value& field = *found;
  if (!field.IsString())
  {
    return "Field '" + std::string(fieldName) + "' is not a string";
  }

  value = field.GetString();
  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::isBoolField(const std::string_view fieldName) const noexcept
{
  if (const std::optional<std::string> error = hasField(fieldName))
  {
    return error;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const rapidjson::Value& field = *found;
  if (!field.IsBool())
  {
    return "Field '" + std::string(fieldName) + "' is not a boolean";
  }

  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::getBoolField(const std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  const rapidjson::Value& document = getDoc();
  if (!parseOk_)
  {
    return parseError_;
  }

  if (!document.IsObject())
  {
    return "JSON document is not an object";
  }

  // Field missing: set nullopt, return no error
  if (findField(fieldName) == nullptr)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const rapidjson::Value& field = *found;
  if (!field.IsBool())
  {
    return "Field '" + std::string(fieldName) + "' is not a boolean";
  }

  value = field.GetBool();
  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::getF32Field(const std::string_view fieldName, std::optional<float>& value) const noexcept
{
  const rapidjson::Value& document = getDoc();
  if (!parseOk_)
  {
    return parseError_;
  }

  if (!document.IsObject())
  {
    return "JSON document is not an object";
  }

  // Field missing: set nullopt, return no error
  if (findField(fieldName) == nullptr)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const rapidjson::Value& field = *found;
  if (!field.IsNumber())
  {
    return "Field '" + std::string(fieldName) + "' is not a number";
  }

  value = field.GetFloat();
  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::getF64Field(const std::string_view fieldName, std::optional<double>& value) const noexcept
{
  const rapidjson::Value& document = getDoc();
  if (!parseOk_)
  {
    return parseError_;
  }

  if (!document.IsObject())
  {
    return "JSON document is not an object";
  }

  // Field missing: set nullopt, return no error
  if (findField(fieldName) == nullptr)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const rapidjson::Value& field = *found;
  if (!field.IsNumber())
  {
    return "Field '" + std::string(fieldName) + "' is not a number";
  }

  value = field.GetDouble();
  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::isArrayField(const std::string_view fieldName) const noexcept
{
  if (const std::optional<std::string> error = hasField(fieldName))
  {
    return error;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const rapidjson::Value& field = *found;
  if (!field.IsArray())
  {
    return "Field '" + std::string(fieldName) + "' is not an array";
  }

  return std::nullopt;
}

std::optional<std::string> RapidJsonReader::getArrayFieldSize(const std::string_view fieldName, std::uint64_t& size) const noexcept
{
  if (const std::optional<std::string> error = isArrayField(fieldName))
  {
    return error;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const rapidjson::Value& field = *found;
  size                          = field.Size();
  return std::nullopt;
}

std::unique_ptr<DataReader> RapidJsonReader::getArrayFieldElement(const std::string_view fieldName, const std::uint64_t index) const noexcept
{
  if (const std::optional<std::string> error = isArrayField(fieldName))
  {
    return nullptr;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return nullptr;
  }

  const rapidjson::Value& field = *found;
  if (index >= field.Size())
  {
    return nullptr;
  }

  const auto& element = *(field.Begin() + static_cast<rapidjson::SizeType>(index)); // index < Size(): checked above
  if (element.IsObject() || element.IsArray())
  {
    return std::make_unique<RapidJsonReader>(element);
  }

  // A scalar element is read as the field detail::arrayElementFieldName() of its reader
  // (scalar field validators read a named field), as NlohmannJsonReader does.
  rapidjson::Document wrapped(rapidjson::kObjectType);
  rapidjson::Value copy;
  copy.CopyFrom(element, wrapped.GetAllocator());
  wrapped.AddMember(rapidjson::StringRef(detail::arrayElementFieldName().c_str()), copy, wrapped.GetAllocator());
  return std::make_unique<RapidJsonReader>(wrapped);
}

std::optional<std::string> RapidJsonReader::isNestedObjectField(const std::string_view fieldName) const noexcept
{
  if (const std::optional<std::string> error = hasField(fieldName))
  {
    return error;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const rapidjson::Value& field = *found;
  if (!field.IsObject())
  {
    return "Field '" + std::string(fieldName) + "' is not an object";
  }

  return std::nullopt;
}

std::unique_ptr<DataReader> RapidJsonReader::getNestedObjectField(const std::string_view fieldName) const noexcept
{
  if (const std::optional<std::string> error = isNestedObjectField(fieldName))
  {
    return nullptr;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    return nullptr;
  }

  const rapidjson::Value& field = *found;
  return std::make_unique<RapidJsonReader>(field);
}

std::optional<std::string> RapidJsonReader::getRawJsonField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  getDoc(); // parses the text on first use
  if (!parseOk_)
  {
    return parseError_;
  }

  const rapidjson::Value* const found = findField(fieldName);
  if (found == nullptr)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const rapidjson::Value& field = *found;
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

std::optional<std::string> RapidJsonReader::unknownField(const std::vector<std::string_view>& known) const noexcept
{
  const rapidjson::Value& document = getDoc();
  if (!parseOk_ || !document.IsObject())
  {
    return std::nullopt;
  }

  for (auto member = document.MemberBegin(); member != document.MemberEnd(); ++member)
  {
    const std::string_view key(member->name.GetString(), member->name.GetStringLength());
    if (std::find(known.begin(), known.end(), key) == known.end())
    {
      return std::string(key);
    }
  }

  return std::nullopt;
}

} // namespace boxpp
