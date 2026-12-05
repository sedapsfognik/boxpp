#include <algorithm>
#include <cctype>

#include <boxpp/adapters/pistache/pistache_header_reader.hpp>

namespace boxpp
{

std::string_view PistacheHeaderReader::getMimeType() const
{
  return "text/plain";
}

PistacheHeaderReader::PistacheHeaderReader(const std::map<std::string, std::string>& headers) : headers_(headers)
{
}

std::string PistacheHeaderReader::normalizeHeaderName(std::string_view name) const noexcept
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

std::optional<std::string> PistacheHeaderReader::hasField(std::string_view fieldName) const noexcept
{
  auto normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, value] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      return std::nullopt;
    }
  }
  return "Header not found";
}

std::optional<std::string> PistacheHeaderReader::isNullField(std::string_view fieldName) const noexcept
{
  return "Pistache headers cannot be null";
}

std::optional<std::string> PistacheHeaderReader::getInt32Field(std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  auto normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, val] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      try
      {
        value = std::stoi(val);
        return std::nullopt;
      }
      catch (...)
      {
        return "Failed to parse header as int32";
      }
    }
  }
  // Field missing: set nullopt, return no error
  value = std::nullopt;
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::getInt8Field(std::string_view fieldName, std::optional<int8_t>& value) const noexcept
{
  std::optional<int32_t> tmp;
  auto err = getInt32Field(fieldName, tmp);
  if (err)
    return err;
  if (!tmp.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }
  value = static_cast<int8_t>(*tmp);
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::getInt16Field(std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  std::optional<int32_t> tmp;
  auto err = getInt32Field(fieldName, tmp);
  if (err)
    return err;
  if (!tmp.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }
  value = static_cast<int16_t>(*tmp);
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::getInt64Field(std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  auto normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, val] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      try
      {
        value = std::stoll(val);
        return std::nullopt;
      }
      catch (...)
      {
        return "Failed to parse header as int64";
      }
    }
  }
  // Field missing: set nullopt, return no error
  value = std::nullopt;
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::getUInt8Field(std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  std::optional<uint32_t> tmp;
  auto err = getUInt32Field(fieldName, tmp);
  if (err)
    return err;
  if (!tmp.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }
  value = static_cast<uint8_t>(*tmp);
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::getUInt16Field(std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  std::optional<uint32_t> tmp;
  auto err = getUInt32Field(fieldName, tmp);
  if (err)
    return err;
  if (!tmp.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }
  value = static_cast<uint16_t>(*tmp);
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::getUInt32Field(std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  auto normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, val] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      try
      {
        value = std::stoul(val);
        return std::nullopt;
      }
      catch (...)
      {
        return "Failed to parse header as uint32";
      }
    }
  }
  // Field missing: set nullopt, return no error
  value = std::nullopt;
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::getUInt64Field(std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  auto normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, val] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      try
      {
        value = std::stoull(val);
        return std::nullopt;
      }
      catch (...)
      {
        return "Failed to parse header as uint64";
      }
    }
  }
  // Field missing: set nullopt, return no error
  value = std::nullopt;
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::isStringField(std::string_view fieldName) const noexcept
{
  return hasField(fieldName);
}

std::optional<std::string> PistacheHeaderReader::getStringField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  auto normalized = normalizeHeaderName(fieldName);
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

std::optional<std::string> PistacheHeaderReader::isBoolField(std::string_view fieldName) const noexcept
{
  auto normalized = normalizeHeaderName(fieldName);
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

std::optional<std::string> PistacheHeaderReader::getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  std::optional<std::string> str;
  auto err = getStringField(fieldName, str);
  if (err)
    return err;
  if (!str.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  std::string s = *str;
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

std::optional<std::string> PistacheHeaderReader::getF32Field(std::string_view fieldName, std::optional<float>& value) const noexcept
{
  auto normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, val] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      try
      {
        value = std::stof(val);
        return std::nullopt;
      }
      catch (...)
      {
        return "Failed to parse header as float";
      }
    }
  }
  // Field missing: set nullopt, return no error
  value = std::nullopt;
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::getF64Field(std::string_view fieldName, std::optional<double>& value) const noexcept
{
  auto normalized = normalizeHeaderName(fieldName);
  for (const auto& [key, val] : headers_)
  {
    if (normalizeHeaderName(key) == normalized)
    {
      try
      {
        value = std::stod(val);
        return std::nullopt;
      }
      catch (...)
      {
        return "Failed to parse header as double";
      }
    }
  }
  // Field missing: set nullopt, return no error
  value = std::nullopt;
  return std::nullopt;
}

std::optional<std::string> PistacheHeaderReader::isArrayField(std::string_view fieldName) const noexcept
{
  return "Headers do not support arrays";
}

std::optional<std::string> PistacheHeaderReader::getArrayFieldSize(std::string_view fieldName, size_t& size) const noexcept
{
  return "Headers do not support arrays";
}

std::unique_ptr<IDataReader> PistacheHeaderReader::getArrayFieldElement(std::string_view fieldName, size_t index) const noexcept
{
  return nullptr;
}

std::optional<std::string> PistacheHeaderReader::isNestedObjectField(std::string_view fieldName) const noexcept
{
  return "Headers do not support nested objects";
}

std::unique_ptr<IDataReader> PistacheHeaderReader::getNestedObjectField(std::string_view fieldName) const noexcept
{
  return nullptr;
}

std::optional<std::string> PistacheHeaderReader::getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return getStringField(fieldName, value);
}

} // namespace boxpp
