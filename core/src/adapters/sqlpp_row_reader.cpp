#include <limits>

#include <boxpp/adapters/nlohmann/nlohmann_reader.hpp>
#include <boxpp/adapters/sqlpp/sqlpp_row_reader.hpp>
#include <nlohmann/json.hpp>

namespace boxpp
{

std::string_view SqlppRowReader::getMimeType() const
{
  return "application/x-sqlpp-row";
}

bool SqlppRowReader::fieldExists(std::string_view name) const noexcept
{
  return scalars_.find(name) != scalars_.end();
}

std::optional<std::string> SqlppRowReader::hasField(std::string_view fieldName) const noexcept
{
  if (!fieldExists(fieldName))
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowReader::isNullField(std::string_view fieldName) const noexcept
{
  // SQL NULL is treated as "field absent" — not as "present but null".
  // Adapters that cannot distinguish null from absent always return error here.
  if (auto err = hasField(fieldName))
  {
    return err;
  }
  return "Field '" + std::string(fieldName) + "' is not null";
}

std::optional<std::string> SqlppRowReader::getInt8Field(std::string_view fieldName, std::optional<int8_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReader::getInt16Field(std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReader::getInt32Field(std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReader::getInt64Field(std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReader::getUInt8Field(std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReader::getUInt16Field(std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReader::getUInt32Field(std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReader::getUInt64Field(std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReader::getF32Field(std::string_view fieldName, std::optional<float>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReader::getF64Field(std::string_view fieldName, std::optional<double>& value) const noexcept
{
  return getNumericField(fieldName, value);
}

std::optional<std::string> SqlppRowReader::isStringField(std::string_view fieldName) const noexcept
{
  auto it = scalars_.find(fieldName);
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

std::optional<std::string> SqlppRowReader::getStringField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  auto it = scalars_.find(fieldName);
  if (it == scalars_.end())
  {
    value = std::nullopt;
    return std::nullopt;
  }
  if (auto* s = std::get_if<std::string>(&it->second))
  {
    value = *s;
    return std::nullopt;
  }
  return "Field '" + std::string(fieldName) + "' is not a string";
}

std::optional<std::string> SqlppRowReader::isBoolField(std::string_view fieldName) const noexcept
{
  auto it = scalars_.find(fieldName);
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

std::optional<std::string> SqlppRowReader::getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  auto it = scalars_.find(fieldName);
  if (it == scalars_.end())
  {
    value = std::nullopt;
    return std::nullopt;
  }
  if (auto* b = std::get_if<bool>(&it->second))
  {
    value = *b;
    return std::nullopt;
  }
  return "Field '" + std::string(fieldName) + "' is not a boolean";
}

std::optional<std::string> SqlppRowReader::isArrayField(std::string_view fieldName) const noexcept
{
  auto it = scalars_.find(fieldName);
  if (it == scalars_.end())
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  auto* s = std::get_if<std::string>(&it->second);
  if (!s)
  {
    return "Field '" + std::string(fieldName) + "' is not a JSON string";
  }
  auto parsed = nlohmann::json::parse(*s, nullptr, false);
  if (parsed.is_discarded())
  {
    return "Field '" + std::string(fieldName) + "' is not valid JSON";
  }
  nlohmann::json wrapper;
  wrapper[std::string(fieldName)] = std::move(parsed);
  NlohmannJsonReader jsonReader(wrapper);
  return jsonReader.isArrayField(fieldName);
}

std::optional<std::string> SqlppRowReader::getArrayFieldSize(std::string_view fieldName, size_t& size) const noexcept
{
  auto it = scalars_.find(fieldName);
  if (it == scalars_.end())
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  auto* s = std::get_if<std::string>(&it->second);
  if (!s)
  {
    return "Field '" + std::string(fieldName) + "' is not a JSON string";
  }
  auto parsed = nlohmann::json::parse(*s, nullptr, false);
  if (parsed.is_discarded())
  {
    return "Field '" + std::string(fieldName) + "' is not valid JSON";
  }
  nlohmann::json wrapper;
  wrapper[std::string(fieldName)] = std::move(parsed);
  NlohmannJsonReader jsonReader(wrapper);
  return jsonReader.getArrayFieldSize(fieldName, size);
}

std::unique_ptr<IDataReader> SqlppRowReader::getArrayFieldElement(std::string_view fieldName, size_t index) const noexcept
{
  auto it = scalars_.find(fieldName);
  if (it == scalars_.end())
  {
    return nullptr;
  }
  auto* s = std::get_if<std::string>(&it->second);
  if (!s)
  {
    return nullptr;
  }
  auto parsed = nlohmann::json::parse(*s, nullptr, false);
  if (parsed.is_discarded())
  {
    return nullptr;
  }
  nlohmann::json wrapper;
  wrapper[std::string(fieldName)] = std::move(parsed);
  auto jsonReader                 = std::make_unique<NlohmannJsonReader>(wrapper);
  return jsonReader->getArrayFieldElement(fieldName, index);
}

std::optional<std::string> SqlppRowReader::isNestedObjectField(std::string_view fieldName) const noexcept
{
  auto it = scalars_.find(fieldName);
  if (it == scalars_.end())
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  auto* s = std::get_if<std::string>(&it->second);
  if (!s)
  {
    return "Field '" + std::string(fieldName) + "' is not a JSON string";
  }
  auto parsed = nlohmann::json::parse(*s, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_object())
  {
    return "Field '" + std::string(fieldName) + "' is not a JSON object";
  }
  return std::nullopt;
}

std::unique_ptr<IDataReader> SqlppRowReader::getNestedObjectField(std::string_view fieldName) const noexcept
{
  auto it = scalars_.find(fieldName);
  if (it == scalars_.end())
  {
    return nullptr;
  }
  auto* s = std::get_if<std::string>(&it->second);
  if (!s)
  {
    return nullptr;
  }
  auto parsed = nlohmann::json::parse(*s, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_object())
  {
    return nullptr;
  }
  return std::make_unique<NlohmannJsonReader>(parsed);
}

std::optional<std::string> SqlppRowReader::getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return getStringField(fieldName, value);
}

} // namespace boxpp
