#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <limits>
#include <optional>
#include <sstream>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/AdapterRegistry.hpp>
#include <boxpp/adapters/detail/NumberText.hpp>
#include <boxpp/adapters/http/UrlParamsReader.hpp>

namespace boxpp
{

namespace
{

// Registers the URL params reader during static initialisation.
bool registerUrlParamsReader() noexcept
{
  AdapterRegistry::instance().registerStringReader("application/x-www-form-urlencoded",
                                                   [](const std::string& data)
                                                   {
                                                     return std::make_unique<UrlParamsReader>(data);
                                                   });

  return true;
}

[[maybe_unused]] const bool urlParamsReaderRegistered = registerUrlParamsReader();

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

std::string_view UrlParamsReader::getMimeType() const noexcept
{
  return "application/x-www-form-urlencoded";
}

UrlParamsReader::UrlParamsReader(const std::string& queryString) noexcept : raw_(queryString)
{
}

UrlParamsReader::UrlParamsReader(const std::map<std::string, std::string>& params) noexcept : params_(params), parsed_(true), parseOk_(true)
{
}

UrlParamsReader::UrlParamsReader(const std::string& pathPattern, const std::string& actualPath, const std::string& queryString) noexcept
  : raw_(queryString)
  , pathPattern_(pathPattern)
  , actualPath_(actualPath)
{
}

std::string UrlParamsReader::urlDecode(const std::string_view text) const noexcept
{
  std::string result;
  result.reserve(text.size());

  std::uint64_t i = 0;
  while (i < text.size())
  {
    const char c = charAt(text, i);
    if (c == '%')
    {
      // %XX: two hex digits; anything else stays as written
      const std::string_view hex = slice(text, i + 1, 2);
      std::uint8_t value         = 0;
      const auto [ptr, ec]       = std::from_chars(hex.data(), hex.data() + hex.size(), value, 16);
      if (hex.size() == 2 && ec == std::errc() && ptr == hex.data() + hex.size())
      {
        result += static_cast<char>(value);
        i += 3;
        continue;
      }
    }

    result += c == '+' ? ' ' : c;
    ++i;
  }

  return result;
}

namespace
{

// The parts of `text` between `separator`s, empty parts dropped when `keepEmpty` is false.
std::vector<std::string_view> splitOn(const std::string_view text, const char separator, const bool keepEmpty) noexcept
{
  std::vector<std::string_view> parts;
  std::uint64_t start = 0;
  while (start <= text.size())
  {
    const std::uint64_t end     = std::min<std::uint64_t>(text.find(separator, start), text.size()); // npos -> end
    const std::string_view part = slice(text, start, end - start);
    if (keepEmpty || !part.empty())
    {
      parts.push_back(part);
    }

    start = end + 1;
  }

  return parts;
}

} // namespace

void UrlParamsReader::parseQueryString() const noexcept
{
  params_.clear();

  // First parse path parameters if we have a pattern
  parsePathParams();

  // Remove leading '?' if present
  const std::string_view raw   = raw_;
  const std::string_view query = charAt(raw, 0) == '?' ? slice(raw, 1) : raw;

  for (const std::string_view pair : splitOn(query, '&', false))
  {
    const std::uint64_t eqPos = pair.find('=');
    if (eqPos != std::string_view::npos)
    {
      params_.insert_or_assign(urlDecode(slice(pair, 0, eqPos)), urlDecode(slice(pair, eqPos + 1)));
    }
    else
    {
      // Key without value
      params_.insert_or_assign(urlDecode(pair), std::string());
    }
  }

  parseOk_ = true;
}

void UrlParamsReader::parsePathParams() const noexcept
{
  if (pathPattern_.empty() || actualPath_.empty())
  {
    return;
  }

  // Match the pattern's parts to the path's, '/' by '/'
  const std::vector<std::string_view> patternParts = splitOn(pathPattern_, '/', false);
  const std::vector<std::string_view> actualParts  = splitOn(actualPath_, '/', false);
  auto actual                                      = actualParts.begin();
  for (const std::string_view pattern : patternParts)
  {
    if (actual == actualParts.end())
    {
      break;
    }

    // A path parameter: {paramName}
    if (pattern.size() >= 3 && charAt(pattern, 0) == '{' && charAt(pattern, pattern.size() - 1) == '}')
    {
      params_.insert_or_assign(std::string(slice(pattern, 1, pattern.size() - 2)), urlDecode(*actual));
    }

    ++actual;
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

  if (params_.find(std::string(fieldName)) == params_.end())
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  return std::nullopt;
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

std::optional<std::string> UrlParamsReader::getInt16Field(const std::string_view fieldName, std::optional<int16_t>& value) const noexcept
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

std::optional<std::string> UrlParamsReader::getInt32Field(const std::string_view fieldName, std::optional<int32_t>& value) const noexcept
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

  const auto it = params_.find(std::string(fieldName));
  if (it == params_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }

  const std::string& text = it->second;
  if (text.empty())
  {
    return "Field '" + std::string(fieldName) + "' is empty";
  }

  // Try to parse as integer
  int64_t number{};
  const std::from_chars_result parsed = std::from_chars(text.data(), text.data() + text.size(), number);
  if (parsed.ec != std::errc())
  {
    return "Field '" + std::string(fieldName) + "' is not a valid integer";
  }

  if (parsed.ptr != text.data() + text.size())
  {
    return "Field '" + std::string(fieldName) + "' has invalid characters after integer";
  }

  value = number;
  return std::nullopt;
}

std::optional<std::string> UrlParamsReader::getUInt8Field(const std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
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

std::optional<std::string> UrlParamsReader::getUInt16Field(const std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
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

std::optional<std::string> UrlParamsReader::getUInt32Field(const std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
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

  const auto it = params_.find(std::string(fieldName));
  if (it == params_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }

  const std::string& text = it->second;
  if (text.empty())
  {
    return "Field '" + std::string(fieldName) + "' is empty";
  }

  // Try to parse as unsigned integer
  uint64_t number{};
  const std::from_chars_result parsed = std::from_chars(text.data(), text.data() + text.size(), number);
  if (parsed.ec != std::errc())
  {
    return "Field '" + std::string(fieldName) + "' is not a valid unsigned integer";
  }

  if (parsed.ptr != text.data() + text.size())
  {
    return "Field '" + std::string(fieldName) + "' has invalid characters after integer";
  }

  value = number;
  return std::nullopt;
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

  const auto it = params_.find(std::string(fieldName));
  if (it == params_.end())
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const std::string& text = it->second;
  if (!(text == "true" || text == "false" || text == "1" || text == "0" || text == "True" || text == "False" || text == "TRUE" || text == "FALSE"))
  {
    return "Field '" + std::string(fieldName) + "' is not a boolean value";
  }

  return std::nullopt;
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

  const auto it = params_.find(std::string(fieldName));
  if (it == params_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }

  const std::string& text = it->second;
  if (text == "true" || text == "True" || text == "TRUE" || text == "1")
  {
    value = true;
    return std::nullopt;
  }
  else if (text == "false" || text == "False" || text == "FALSE" || text == "0")
  {
    value = false;
    return std::nullopt;
  }

  return "Field '" + std::string(fieldName) + "' is not a valid boolean value";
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

  const auto it = params_.find(std::string(fieldName));
  if (it == params_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }

  const std::string& text = it->second;
  if (text.empty())
  {
    return "Field '" + std::string(fieldName) + "' is empty";
  }

  const std::optional<double> parsed = detail::numberFromText<double>(text);
  if (!parsed)
  {
    return "Field '" + std::string(fieldName) + "' is not a valid number";
  }

  value = *parsed;
  return std::nullopt;
}

std::optional<std::string> UrlParamsReader::getF32Field(const std::string_view fieldName, std::optional<float>& value) const noexcept
{
  std::optional<double> asDouble;
  if (const std::optional<std::string> error = getF64Field(fieldName, asDouble))
  {
    return error;
  }

  if (!asDouble.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  if (*asDouble < -static_cast<double>(std::numeric_limits<float>::max()) || *asDouble > static_cast<double>(std::numeric_limits<float>::max()))
  {
    return "Field '" + std::string(fieldName) + "' value out of range for float";
  }

  value = static_cast<float>(*asDouble);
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

std::unique_ptr<DataReader> UrlParamsReader::getArrayFieldElement([[maybe_unused]] const std::string_view fieldName,
                                                                  [[maybe_unused]] const std::uint64_t index) const noexcept
{
  return nullptr;
}

std::optional<std::string> UrlParamsReader::isNestedObjectField(const std::string_view fieldName) const noexcept
{
  // URL params don't support nested objects
  return "Field '" + std::string(fieldName) + "' - URL params don't support nested objects";
}

std::unique_ptr<DataReader> UrlParamsReader::getNestedObjectField([[maybe_unused]] const std::string_view fieldName) const noexcept
{
  return nullptr;
}

std::optional<std::string> UrlParamsReader::getRawJsonField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return getStringField(fieldName, value);
}

} // namespace boxpp
