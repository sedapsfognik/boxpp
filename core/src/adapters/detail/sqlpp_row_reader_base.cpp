#include <cstdint>
#include <limits>
#include <memory>
#include <string>

#include <boxpp/adapters/detail/sqlpp_row_reader_base.hpp>
#include <boxpp/safe.hpp>

// JSON text columns (MySQL JSON, PostgreSQL JSON/JSONB, or JSON in TEXT) feed
// array and nested-object fields through the JSON adapter this build uses.
// Referenced directly rather than through AdapterRegistry: boxpp_core is a
// static library, and the registry entry alone does not make the linker keep
// the adapter.
#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
#include <boxpp/adapters/json/rapidjson/rapidjson_reader.hpp>
#else
#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#endif

namespace boxpp::detail
{

namespace
{

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
using JsonReader = RapidJsonReader;
#else
using JsonReader = NlohmannJsonReader;
#endif

std::string jsonEscape(const std::string_view text) noexcept
{
  std::string out;
  out.reserve(text.size());
  for (const char c : text)
  {
    if (c == '"' || c == '\\')
    {
      out.push_back('\\');
      out.push_back(c);
    }
    else if (static_cast<std::uint8_t>(c) < 0x20)
    {
      constexpr std::string_view kHex = "0123456789abcdef";
      out += "\\u00";
      out.push_back(charAt(kHex, (static_cast<std::uint8_t>(c) >> 4) & 0xF));
      out.push_back(charAt(kHex, static_cast<std::uint8_t>(c) & 0xF));
    }
    else
    {
      out.push_back(c);
    }
  }
  return out;
}

} // namespace

const SqlppRowReaderBase::ScalarValue* SqlppRowReaderBase::findScalar(const std::string_view fieldName) const noexcept
{
  const auto it = scalars_.find(fieldName);
  return it == scalars_.end() ? nullptr : &it->second;
}

bool SqlppRowReaderBase::fieldExists(const std::string_view name) const noexcept
{
  return scalars_.find(name) != scalars_.end();
}

std::optional<std::string> SqlppRowReaderBase::hasField(const std::string_view fieldName) const noexcept
{
  if (!fieldExists(fieldName))
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowReaderBase::isNullField(const std::string_view fieldName) const noexcept
{
  // SQL NULL is treated as "field absent" — not as "present but null".
  // Adapters that cannot distinguish null from absent always return error here.
  if (auto err = hasField(fieldName))
  {
    return err;
  }
  return "Field '" + std::string(fieldName) + "' is not null";
}

std::optional<std::string> SqlppRowReaderBase::getInt8Field(const std::string_view fieldName, std::optional<int8_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReaderBase::getInt16Field(const std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReaderBase::getInt32Field(const std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReaderBase::getInt64Field(const std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReaderBase::getUInt8Field(const std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReaderBase::getUInt16Field(const std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReaderBase::getUInt32Field(const std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReaderBase::getUInt64Field(const std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReaderBase::getF32Field(const std::string_view fieldName, std::optional<float>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReaderBase::getF64Field(const std::string_view fieldName, std::optional<double>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReaderBase::isStringField(const std::string_view fieldName) const noexcept
{
  const auto it = scalars_.find(fieldName);
  if (it == scalars_.end())
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  if (!std::holds_alternative<std::string>(it->second))
  {
    return "Field '" + std::string(fieldName) + "' is not a string";
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowReaderBase::getStringField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  const auto it = scalars_.find(fieldName);
  if (it == scalars_.end())
  {
    value = std::nullopt;
    return std::nullopt;
  }
  if (const auto* s = std::get_if<std::string>(&it->second))
  {
    value = *s;
    return std::nullopt;
  }
  return "Field '" + std::string(fieldName) + "' is not a string";
}

std::optional<std::string> SqlppRowReaderBase::isBoolField(const std::string_view fieldName) const noexcept
{
  const auto it = scalars_.find(fieldName);
  if (it == scalars_.end())
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  if (!std::holds_alternative<bool>(it->second))
  {
    return "Field '" + std::string(fieldName) + "' is not a boolean";
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowReaderBase::getBoolField(const std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  const auto it = scalars_.find(fieldName);
  if (it == scalars_.end())
  {
    value = std::nullopt;
    return std::nullopt;
  }
  if (const auto* b = std::get_if<bool>(&it->second))
  {
    value = *b;
    return std::nullopt;
  }
  return "Field '" + std::string(fieldName) + "' is not a boolean";
}

// A JSON reader over {"<fieldName>": <the column's JSON text>}, so the JSON
// adapter's field queries see the column's value under its own name. Errors:
// the field is absent/NULL or not a string column, or its text is not valid JSON.
// The column text is never echoed into error messages.
std::optional<std::string> SqlppRowReaderBase::jsonFieldReader(const std::string_view fieldName, std::unique_ptr<IDataReader>& reader) const noexcept
{
  const auto* scalar = findScalar(fieldName);
  if (!scalar)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  const auto* text = std::get_if<std::string>(scalar);
  if (!text)
  {
    return "Field '" + std::string(fieldName) + "' is not a JSON string";
  }

  const std::string name = jsonEscape(fieldName);
  auto json              = std::make_unique<JsonReader>("{\"" + name + "\":" + *text + "}");
  if (json->hasField(fieldName))
  {
    return "Field '" + std::string(fieldName) + "' is not valid JSON";
  }
  reader = std::move(json);
  return std::nullopt;
}

std::optional<std::string> SqlppRowReaderBase::isArrayField(const std::string_view fieldName) const noexcept
{
  std::unique_ptr<IDataReader> json;
  if (auto err = jsonFieldReader(fieldName, json))
  {
    return err;
  }
  return json->isArrayField(fieldName);
}

std::optional<std::string> SqlppRowReaderBase::getArrayFieldSize(const std::string_view fieldName, std::uint64_t& size) const noexcept
{
  std::unique_ptr<IDataReader> json;
  if (auto err = jsonFieldReader(fieldName, json))
  {
    return err;
  }
  return json->getArrayFieldSize(fieldName, size);
}

std::unique_ptr<IDataReader> SqlppRowReaderBase::getArrayFieldElement(const std::string_view fieldName, const std::uint64_t index) const noexcept
{
  std::unique_ptr<IDataReader> json;
  if (jsonFieldReader(fieldName, json))
  {
    return nullptr;
  }
  return json->getArrayFieldElement(fieldName, index);
}

std::optional<std::string> SqlppRowReaderBase::isNestedObjectField(const std::string_view fieldName) const noexcept
{
  std::unique_ptr<IDataReader> json;
  if (auto err = jsonFieldReader(fieldName, json))
  {
    return err;
  }
  if (json->isNestedObjectField(fieldName))
  {
    return "Field '" + std::string(fieldName) + "' is not a JSON object";
  }
  return std::nullopt;
}

std::unique_ptr<IDataReader> SqlppRowReaderBase::getNestedObjectField(const std::string_view fieldName) const noexcept
{
  std::unique_ptr<IDataReader> json;
  if (jsonFieldReader(fieldName, json))
  {
    return nullptr;
  }
  return json->getNestedObjectField(fieldName);
}

std::optional<std::string> SqlppRowReaderBase::getRawJsonField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return getStringField(fieldName, value);
}

} // namespace boxpp::detail
