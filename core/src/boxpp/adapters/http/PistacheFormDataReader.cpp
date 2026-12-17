#include <cstdint>

#include <boxpp/adapters/detail/NumberText.hpp>
#include <boxpp/adapters/http/PistacheFormDataReader.hpp>

namespace boxpp
{

std::string_view PistacheFormDataReader::getMimeType() const noexcept
{
  return "multipart/form-data";
}

PistacheFormDataReader::PistacheFormDataReader(const std::map<std::string, std::string>& formData) noexcept : formData_(formData)
{
}

std::optional<std::string> PistacheFormDataReader::hasField(const std::string_view fieldName) const noexcept
{
  if (formData_.find(std::string(fieldName)) != formData_.end())
  {
    return std::nullopt;
  }

  return "Field not found";
}

std::optional<std::string> PistacheFormDataReader::isNullField(const std::string_view /*fieldName*/) const noexcept
{
  return "Form data fields cannot be null";
}

std::optional<std::string> PistacheFormDataReader::getInt32Field(const std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  const auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }

  const std::optional<std::int32_t> parsed = detail::numberFromText<std::int32_t>(it->second);
  if (!parsed)
  {
    return "Failed to parse field as int32";
  }

  value = *parsed;
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::getInt8Field(const std::string_view fieldName, std::optional<int8_t>& value) const noexcept
{
  std::optional<int32_t> asInt32;
  const std::optional<std::string> error = getInt32Field(fieldName, asInt32);
  if (error)
  {
    return error;
  }

  if (!asInt32.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  value = static_cast<int8_t>(*asInt32);
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::getInt16Field(const std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  std::optional<int32_t> asInt32;
  const std::optional<std::string> error = getInt32Field(fieldName, asInt32);
  if (error)
  {
    return error;
  }

  if (!asInt32.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  value = static_cast<int16_t>(*asInt32);
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::getInt64Field(const std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  const auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }

  const std::optional<std::int64_t> parsed = detail::numberFromText<std::int64_t>(it->second);
  if (!parsed)
  {
    return "Failed to parse field as int64";
  }

  value = *parsed;
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::getUInt8Field(const std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  std::optional<uint32_t> asUInt32;
  const std::optional<std::string> error = getUInt32Field(fieldName, asUInt32);
  if (error)
  {
    return error;
  }

  if (!asUInt32.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  value = static_cast<uint8_t>(*asUInt32);
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::getUInt16Field(const std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  std::optional<uint32_t> asUInt32;
  const std::optional<std::string> error = getUInt32Field(fieldName, asUInt32);
  if (error)
  {
    return error;
  }

  if (!asUInt32.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  value = static_cast<uint16_t>(*asUInt32);
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::getUInt32Field(const std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  const auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }

  const std::optional<std::uint32_t> parsed = detail::numberFromText<std::uint32_t>(it->second);
  if (!parsed)
  {
    return "Failed to parse field as uint32";
  }

  value = *parsed;
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::getUInt64Field(const std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  const auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }

  const std::optional<std::uint64_t> parsed = detail::numberFromText<std::uint64_t>(it->second);
  if (!parsed)
  {
    return "Failed to parse field as uint64";
  }

  value = *parsed;
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::isStringField(const std::string_view fieldName) const noexcept
{
  return hasField(fieldName);
}

std::optional<std::string> PistacheFormDataReader::getStringField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  const auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }

  value = it->second;
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::isBoolField(const std::string_view fieldName) const noexcept
{
  const auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  std::string s = it->second;
  std::transform(s.begin(),
                 s.end(),
                 s.begin(),
                 [](unsigned char c)
                 {
                   return std::tolower(c);
                 });

  if (s == "true" || s == "1" || s == "false" || s == "0")
  {
    return std::nullopt;
  }

  return "Field '" + std::string(fieldName) + "' is not a boolean";
}

std::optional<std::string> PistacheFormDataReader::getBoolField(const std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  std::optional<std::string> text;
  const std::optional<std::string> error = getStringField(fieldName, text);
  if (error)
  {
    return error;
  }

  if (!text.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  std::string s = *text;
  std::transform(s.begin(),
                 s.end(),
                 s.begin(),
                 [](unsigned char c)
                 {
                   return std::tolower(c);
                 });

  if (s == "true" || s == "1")
  {
    value = true;
    return std::nullopt;
  }
  else if (s == "false" || s == "0")
  {
    value = false;
    return std::nullopt;
  }

  return "Invalid boolean value";
}

std::optional<std::string> PistacheFormDataReader::getF32Field(const std::string_view fieldName, std::optional<float>& value) const noexcept
{
  const auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }

  const std::optional<float> parsed = detail::numberFromText<float>(it->second);
  if (!parsed)
  {
    return "Failed to parse field as float";
  }

  value = *parsed;
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::getF64Field(const std::string_view fieldName, std::optional<double>& value) const noexcept
{
  const auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }

  const std::optional<double> parsed = detail::numberFromText<double>(it->second);
  if (!parsed)
  {
    return "Failed to parse field as double";
  }

  value = *parsed;
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::isArrayField(const std::string_view /*fieldName*/) const noexcept
{
  return "Form data does not support arrays";
}

std::optional<std::string> PistacheFormDataReader::getArrayFieldSize(const std::string_view /*fieldName*/, std::uint64_t& /*size*/) const noexcept
{
  return "Form data does not support arrays";
}

std::unique_ptr<DataReader> PistacheFormDataReader::getArrayFieldElement(const std::string_view /*fieldName*/, const std::uint64_t /*index*/) const noexcept
{
  return nullptr;
}

std::optional<std::string> PistacheFormDataReader::isNestedObjectField(const std::string_view /*fieldName*/) const noexcept
{
  return "Form data does not support nested objects";
}

std::unique_ptr<DataReader> PistacheFormDataReader::getNestedObjectField(const std::string_view /*fieldName*/) const noexcept
{
  return nullptr;
}

std::optional<std::string> PistacheFormDataReader::getRawJsonField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return getStringField(fieldName, value);
}

} // namespace boxpp
