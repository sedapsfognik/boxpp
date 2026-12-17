#include <algorithm>
#include <cctype>
#include <cstdint>

#include <boxpp/adapters/detail/NumberText.hpp>
#include <boxpp/adapters/http/PistacheHeaderReader.hpp>

namespace boxpp
{

std::string_view PistacheHeaderReader::getMimeType() const noexcept
{
  return "text/plain";
}

PistacheHeaderReader::PistacheHeaderReader(const std::map<std::string, std::string>& headers) noexcept : headers_(headers)
{
}

std::string PistacheHeaderReader::normalizeHeaderName(const std::string_view name) const noexcept
{
  std::string result(name);
  std::transform(result.begin(),
                 result.end(),
                 result.begin(),
                 [](unsigned char c)
                 {
                   return std::tolower(c);
                 });

  return result;
}

std::optional<std::string> PistacheHeaderReader::hasField(const std::string_view fieldName) const noexcept
{
  const std::string normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, value] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      return std::nullopt;
    }
  }

  return "Header not found";
}

std::optional<std::string> PistacheHeaderReader::isNullField(const std::string_view /*fieldName*/) const noexcept
{
  return "Pistache headers cannot be null";
}

std::optional<std::string> PistacheHeaderReader::getInt32Field(const std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  const std::string normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, val] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      const std::optional<std::int32_t> parsed = detail::numberFromText<std::int32_t>(val);
      if (!parsed)
      {
        return "Failed to parse header as int32";
      }

      value = *parsed;
      return std::nullopt;
    }
  }

  // Field missing: set nullopt, return no error
  value = std::nullopt;
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::getInt8Field(const std::string_view fieldName, std::optional<int8_t>& value) const noexcept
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

std::optional<std::string> PistacheHeaderReader::getInt16Field(const std::string_view fieldName, std::optional<int16_t>& value) const noexcept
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

std::optional<std::string> PistacheHeaderReader::getInt64Field(const std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  const std::string normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, val] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      const std::optional<std::int64_t> parsed = detail::numberFromText<std::int64_t>(val);
      if (!parsed)
      {
        return "Failed to parse header as int64";
      }

      value = *parsed;
      return std::nullopt;
    }
  }

  // Field missing: set nullopt, return no error
  value = std::nullopt;
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::getUInt8Field(const std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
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

std::optional<std::string> PistacheHeaderReader::getUInt16Field(const std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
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

std::optional<std::string> PistacheHeaderReader::getUInt32Field(const std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  const std::string normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, val] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      const std::optional<std::uint32_t> parsed = detail::numberFromText<std::uint32_t>(val);
      if (!parsed)
      {
        return "Failed to parse header as uint32";
      }

      value = *parsed;
      return std::nullopt;
    }
  }

  // Field missing: set nullopt, return no error
  value = std::nullopt;
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::getUInt64Field(const std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  const std::string normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, val] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      const std::optional<std::uint64_t> parsed = detail::numberFromText<std::uint64_t>(val);
      if (!parsed)
      {
        return "Failed to parse header as uint64";
      }

      value = *parsed;
      return std::nullopt;
    }
  }

  // Field missing: set nullopt, return no error
  value = std::nullopt;
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::isStringField(const std::string_view fieldName) const noexcept
{
  return hasField(fieldName);
}

std::optional<std::string> PistacheHeaderReader::getStringField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  const std::string normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, val] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      value = val;
      return std::nullopt;
    }
  }

  // Field missing: set nullopt, return no error
  value = std::nullopt;
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::isBoolField(const std::string_view fieldName) const noexcept
{
  const std::string normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, value] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      std::string s = value;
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
  }

  return "Header '" + std::string(fieldName) + "' not found";
}

std::optional<std::string> PistacheHeaderReader::getBoolField(const std::string_view fieldName, std::optional<bool>& value) const noexcept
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

std::optional<std::string> PistacheHeaderReader::getF32Field(const std::string_view fieldName, std::optional<float>& value) const noexcept
{
  const std::string normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, val] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      const std::optional<float> parsed = detail::numberFromText<float>(val);
      if (!parsed)
      {
        return "Failed to parse header as float";
      }

      value = *parsed;
      return std::nullopt;
    }
  }

  // Field missing: set nullopt, return no error
  value = std::nullopt;
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::getF64Field(const std::string_view fieldName, std::optional<double>& value) const noexcept
{
  const std::string normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, val] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      const std::optional<double> parsed = detail::numberFromText<double>(val);
      if (!parsed)
      {
        return "Failed to parse header as double";
      }

      value = *parsed;
      return std::nullopt;
    }
  }

  // Field missing: set nullopt, return no error
  value = std::nullopt;
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::isArrayField(const std::string_view /*fieldName*/) const noexcept
{
  return "Headers do not support arrays";
}

std::optional<std::string> PistacheHeaderReader::getArrayFieldSize(const std::string_view /*fieldName*/, std::uint64_t& /*size*/) const noexcept
{
  return "Headers do not support arrays";
}

std::unique_ptr<DataReader> PistacheHeaderReader::getArrayFieldElement(const std::string_view /*fieldName*/, const std::uint64_t /*index*/) const noexcept
{
  return nullptr;
}

std::optional<std::string> PistacheHeaderReader::isNestedObjectField(const std::string_view /*fieldName*/) const noexcept
{
  return "Headers do not support nested objects";
}

std::unique_ptr<DataReader> PistacheHeaderReader::getNestedObjectField(const std::string_view /*fieldName*/) const noexcept
{
  return nullptr;
}

std::optional<std::string> PistacheHeaderReader::getRawJsonField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return getStringField(fieldName, value);
}

} // namespace boxpp
