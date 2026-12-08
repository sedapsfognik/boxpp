#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <limits>
#include <optional>
#include <sstream>
#include <vector>

#include <boxpp/adapters/adapter_registry.hpp>
#include <boxpp/adapters/pistache/url_params_reader.hpp>

namespace boxpp
{

namespace
{

// Auto-register URL params reader
struct UrlParamsReaderRegistrar
{
  UrlParamsReaderRegistrar()
  {
    AdapterRegistry::instance().registerStringReader("application/x-www-form-urlencoded",
                                                     [](const std::string& data)
                                                     {
                                                       return std::make_unique<UrlParamsReader>(data);
                                                     });
  }
};

static UrlParamsReaderRegistrar urlParamsReaderRegistrar;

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

std::string_view UrlParamsReader::getMimeType() const
{
  return "application/x-www-form-urlencoded";
}

UrlParamsReader::UrlParamsReader(const std::string& queryString) : raw_(queryString)
{
}

UrlParamsReader::UrlParamsReader(const std::map<std::string, std::string>& params) : params_(params), parsed_(true), parseOk_(true)
{
}

UrlParamsReader::UrlParamsReader(const std::string& pathPattern, const std::string& actualPath, const std::string& queryString)
  : raw_(queryString)
  , pathPattern_(pathPattern)
  , actualPath_(actualPath)
{
}

std::string UrlParamsReader::urlDecode(const std::string& str) const noexcept
{
  try
  {
    std::string result;
    result.reserve(str.size());

    for (std::uint64_t i = 0; i < str.size(); ++i)
    {
      if (str[i] == '%' && i + 2 < str.size())
      {
        // URL encoded character
        std::int32_t value    = 0;
        const std::string hex = str.substr(i + 1, 2);
        const auto [ptr, ec]  = std::from_chars(hex.data(), hex.data() + hex.size(), value, 16);
        if (ec == std::errc())
        {
          result += static_cast<char>(value);
          i += 2;
        }
        else
        {
          result += str[i];
        }
      }
      else if (str[i] == '+')
      {
        result += ' ';
      }
      else
      {
        result += str[i];
      }
    }
    return result;
  }
  catch (...)
  {
    return str;
  }
}

void UrlParamsReader::parseQueryString() const noexcept
{
  try
  {
    params_.clear();

    // First parse path parameters if we have a pattern
    parsePathParams();

    // Remove leading '?' if present
    const std::string query = (!raw_.empty() && raw_[0] == '?') ? raw_.substr(1) : raw_;

    // Split by '&'
    std::uint64_t pos = 0;
    while (pos < query.size())
    {
      const std::uint64_t ampPos = std::min(query.find('&', pos), query.size()); // npos -> end

      const std::string pair    = query.substr(pos, ampPos - pos);
      const std::uint64_t eqPos = pair.find('=');

      if (eqPos != std::string::npos)
      {
        const std::string key   = urlDecode(pair.substr(0, eqPos));
        const std::string value = urlDecode(pair.substr(eqPos + 1));
        params_[key]            = value;
      }
      else if (!pair.empty())
      {
        // Key without value
        params_[urlDecode(pair)] = "";
      }

      pos = ampPos + 1;
    }

    parseOk_ = true;
  }
  catch (...)
  {
    parseOk_    = false;
    parseError_ = "Failed to parse query string: " + raw_;
  }
}

void UrlParamsReader::parsePathParams() const noexcept
{
  if (pathPattern_.empty() || actualPath_.empty())
  {
    return;
  }

  try
  {
    // Split pattern and actual path by '/'
    const auto split = [](const std::string& s)
    {
      std::vector<std::string> parts;
      std::uint64_t start = 0;
      while (start < s.size())
      {
        if (s[start] == '/')
        {
          ++start;
          continue;
        }
        const std::uint64_t end = std::min(s.find('/', start), s.size()); // npos -> end
        parts.push_back(s.substr(start, end - start));
        start = end + 1;
      }
      return parts;
    };

    const auto patternParts = split(pathPattern_);
    const auto actualParts  = split(actualPath_);

    // Match pattern parts to actual parts
    const std::uint64_t minSize = std::min(patternParts.size(), actualParts.size());
    for (std::uint64_t i = 0; i < minSize; ++i)
    {
      const auto& pattern = patternParts[i];
      const auto& actual  = actualParts[i];

      // Check if this is a path parameter {paramName}
      if (pattern.size() >= 3 && pattern.front() == '{' && pattern.back() == '}')
      {
        const std::string paramName = pattern.substr(1, pattern.size() - 2);
        params_[paramName]          = urlDecode(actual);
      }
    }
  }
  catch (...)
  {
    // Silently ignore path parsing errors
  }
}

std::optional<std::string> UrlParamsReader::hasField(const std::string_view fieldName) const noexcept
{
  if (!parsed_)
  {
    parseQueryString();
    parsed_ = true;
  }
  if (!parseOk_)
  {
    return parseError_;
  }
  try
  {
    if (params_.find(std::string(fieldName)) == params_.end())
    {
      return "Field '" + std::string(fieldName) + "' not found";
    }
    return std::nullopt;
  }
  catch (...)
  {
    return "Exception checking field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> UrlParamsReader::isNullField(const std::string_view fieldName) const noexcept
{
  // URL parameters cannot represent explicit null values.
  (void)fieldName;
  return "URL parameters do not support explicit null values";
}

std::optional<std::string> UrlParamsReader::getInt8Field(const std::string_view fieldName, std::optional<int8_t>& value) const noexcept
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

std::optional<std::string> UrlParamsReader::getInt16Field(const std::string_view fieldName, std::optional<int16_t>& value) const noexcept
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

std::optional<std::string> UrlParamsReader::getInt32Field(const std::string_view fieldName, std::optional<int32_t>& value) const noexcept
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

std::optional<std::string> UrlParamsReader::getInt64Field(const std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  if (!parsed_)
  {
    parseQueryString();
    parsed_ = true;
  }
  if (!parseOk_)
  {
    return parseError_;
  }
  try
  {
    const auto it = params_.find(std::string(fieldName));
    if (it == params_.end())
    {
      // Field missing: set nullopt, return no error
      value = std::nullopt;
      return std::nullopt;
    }

    const std::string& str = it->second;
    if (str.empty())
    {
      return "Field '" + std::string(fieldName) + "' is empty";
    }

    // Try to parse as integer
    int64_t tmp;
    const auto [ptr, ec] = std::from_chars(str.data(), str.data() + str.size(), tmp);
    if (ec != std::errc())
    {
      return "Field '" + std::string(fieldName) + "' is not a valid integer";
    }
    if (ptr != str.data() + str.size())
    {
      return "Field '" + std::string(fieldName) + "' has invalid characters after integer";
    }
    value = tmp;
    return std::nullopt;
  }
  catch (...)
  {
    return "Exception reading field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> UrlParamsReader::getUInt8Field(const std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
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

std::optional<std::string> UrlParamsReader::getUInt16Field(const std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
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

std::optional<std::string> UrlParamsReader::getUInt32Field(const std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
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

std::optional<std::string> UrlParamsReader::getUInt64Field(const std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  if (!parsed_)
  {
    parseQueryString();
    parsed_ = true;
  }
  if (!parseOk_)
  {
    return parseError_;
  }
  try
  {
    const auto it = params_.find(std::string(fieldName));
    if (it == params_.end())
    {
      // Field missing: set nullopt, return no error
      value = std::nullopt;
      return std::nullopt;
    }

    const std::string& str = it->second;
    if (str.empty())
    {
      return "Field '" + std::string(fieldName) + "' is empty";
    }

    // Try to parse as unsigned integer
    uint64_t tmp;
    const auto [ptr, ec] = std::from_chars(str.data(), str.data() + str.size(), tmp);
    if (ec != std::errc())
    {
      return "Field '" + std::string(fieldName) + "' is not a valid unsigned integer";
    }
    if (ptr != str.data() + str.size())
    {
      return "Field '" + std::string(fieldName) + "' has invalid characters after integer";
    }
    value = tmp;
    return std::nullopt;
  }
  catch (...)
  {
    return "Exception reading field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> UrlParamsReader::isStringField(const std::string_view fieldName) const noexcept
{
  // All URL params are strings
  return hasField(fieldName);
}

std::optional<std::string> UrlParamsReader::getStringField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  if (!parsed_)
  {
    parseQueryString();
    parsed_ = true;
  }
  if (!parseOk_)
  {
    return parseError_;
  }
  try
  {
    const auto it = params_.find(std::string(fieldName));
    if (it == params_.end())
    {
      // Field missing: set nullopt, return no error
      value = std::nullopt;
      return std::nullopt;
    }
    value = it->second;
    return std::nullopt;
  }
  catch (...)
  {
    return "Exception reading field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> UrlParamsReader::isBoolField(const std::string_view fieldName) const noexcept
{
  if (!parsed_)
  {
    parseQueryString();
    parsed_ = true;
  }
  if (!parseOk_)
  {
    return parseError_;
  }
  try
  {
    const auto it = params_.find(std::string(fieldName));
    if (it == params_.end())
    {
      return "Field '" + std::string(fieldName) + "' not found";
    }
    const std::string& str = it->second;
    if (!(str == "true" || str == "false" || str == "1" || str == "0" || str == "True" || str == "False" || str == "TRUE" || str == "FALSE"))
    {
      return "Field '" + std::string(fieldName) + "' is not a boolean value";
    }
    return std::nullopt;
  }
  catch (...)
  {
    return "Exception checking field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> UrlParamsReader::getBoolField(const std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  if (!parsed_)
  {
    parseQueryString();
    parsed_ = true;
  }
  if (!parseOk_)
  {
    return parseError_;
  }
  try
  {
    const auto it = params_.find(std::string(fieldName));
    if (it == params_.end())
    {
      // Field missing: set nullopt, return no error
      value = std::nullopt;
      return std::nullopt;
    }
    const std::string& str = it->second;
    if (str == "true" || str == "True" || str == "TRUE" || str == "1")
    {
      value = true;
      return std::nullopt;
    }
    else if (str == "false" || str == "False" || str == "FALSE" || str == "0")
    {
      value = false;
      return std::nullopt;
    }
    return "Field '" + std::string(fieldName) + "' is not a valid boolean value";
  }
  catch (...)
  {
    return "Exception reading field '" + std::string(fieldName) + "'";
  }
}

std::optional<std::string> UrlParamsReader::getF64Field(const std::string_view fieldName, std::optional<double>& value) const noexcept
{
  if (!parsed_)
  {
    parseQueryString();
    parsed_ = true;
  }
  if (!parseOk_)
  {
    return parseError_;
  }
  try
  {
    const auto it = params_.find(std::string(fieldName));
    if (it == params_.end())
    {
      // Field missing: set nullopt, return no error
      value = std::nullopt;
      return std::nullopt;
    }

    const std::string& str = it->second;
    if (str.empty())
    {
      return "Field '" + std::string(fieldName) + "' is empty";
    }

    // Try to parse as double
    std::size_t pos  = 0; // std::stod writes a std::size_t
    const double tmp = std::stod(str, &pos);
    if (pos != str.size())
    {
      return "Field '" + std::string(fieldName) + "' has invalid characters after number";
    }
    value = tmp;
    return std::nullopt;
  }
  catch (...)
  {
    return "Exception reading field '" + std::string(fieldName) + "' as double";
  }
}

std::optional<std::string> UrlParamsReader::getF32Field(const std::string_view fieldName, std::optional<float>& value) const noexcept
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

std::optional<std::string> UrlParamsReader::isArrayField(const std::string_view fieldName) const noexcept
{
  // URL params don't support arrays in the traditional sense
  // Could support ?arr[]=1&arr[]=2 syntax in the future
  return "Field '" + std::string(fieldName) + "' - URL params don't support arrays";
}

std::optional<std::string> UrlParamsReader::getArrayFieldSize(const std::string_view fieldName, [[maybe_unused]] std::uint64_t& size) const noexcept
{
  return "Field '" + std::string(fieldName) + "' - URL params don't support arrays";
}

std::unique_ptr<IDataReader> UrlParamsReader::getArrayFieldElement([[maybe_unused]] const std::string_view fieldName,
                                                                   [[maybe_unused]] const std::uint64_t index) const noexcept
{
  return nullptr;
}

std::optional<std::string> UrlParamsReader::isNestedObjectField(const std::string_view fieldName) const noexcept
{
  // URL params don't support nested objects
  return "Field '" + std::string(fieldName) + "' - URL params don't support nested objects";
}

std::unique_ptr<IDataReader> UrlParamsReader::getNestedObjectField([[maybe_unused]] const std::string_view fieldName) const noexcept
{
  return nullptr;
}

std::optional<std::string> UrlParamsReader::getRawJsonField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return getStringField(fieldName, value);
}

} // namespace boxpp
