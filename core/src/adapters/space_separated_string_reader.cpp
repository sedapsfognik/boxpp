#include <cctype>
#include <charconv>
#include <cstdint>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/adapters/string/space_separated_string_reader.hpp>

namespace boxpp
{

namespace
{

template<typename T>
std::optional<std::string> parseSignedInt(const std::string_view fieldName, const std::string& raw, std::optional<T>& out) noexcept
{
  int64_t tmp{};
  const auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), tmp);
  if (ec != std::errc{} || ptr != raw.data() + raw.size())
  {
    return "Field '" + std::string(fieldName) + "' cannot be parsed as integer: '" + raw + "'";
  }
  constexpr auto lo = static_cast<int64_t>(std::numeric_limits<T>::min());
  constexpr auto hi = static_cast<int64_t>(std::numeric_limits<T>::max());
  if (tmp < lo || tmp > hi)
  {
    return "Field '" + std::string(fieldName) + "' value out of range";
  }
  out = static_cast<T>(tmp);
  return std::nullopt;
}

template<>
std::optional<std::string> parseSignedInt<int64_t>(std::string_view fieldName, const std::string& raw, std::optional<int64_t>& out) noexcept
{
  int64_t tmp{};
  const auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), tmp);
  if (ec != std::errc{} || ptr != raw.data() + raw.size())
  {
    return "Field '" + std::string(fieldName) + "' cannot be parsed as integer: '" + raw + "'";
  }
  out = tmp;
  return std::nullopt;
}

template<typename T>
std::optional<std::string> parseUnsignedInt(const std::string_view fieldName, const std::string& raw, std::optional<T>& out) noexcept
{
  uint64_t tmp{};
  const auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), tmp);
  if (ec != std::errc{} || ptr != raw.data() + raw.size())
  {
    return "Field '" + std::string(fieldName) + "' cannot be parsed as unsigned integer: '" + raw + "'";
  }
  constexpr auto hi = static_cast<uint64_t>(std::numeric_limits<T>::max());
  if (tmp > hi)
  {
    return "Field '" + std::string(fieldName) + "' value out of range";
  }
  out = static_cast<T>(tmp);
  return std::nullopt;
}

template<>
std::optional<std::string> parseUnsignedInt<uint64_t>(std::string_view fieldName, const std::string& raw, std::optional<uint64_t>& out) noexcept
{
  uint64_t tmp{};
  const auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), tmp);
  if (ec != std::errc{} || ptr != raw.data() + raw.size())
  {
    return "Field '" + std::string(fieldName) + "' cannot be parsed as unsigned integer: '" + raw + "'";
  }
  out = tmp;
  return std::nullopt;
}

std::optional<std::string> parseDouble(const std::string_view fieldName, const std::string& raw, double& out) noexcept
{
  try
  {
    std::size_t pos{}; // std::stod writes a std::size_t
    out = std::stod(raw, &pos);
    if (pos != raw.size())
    {
      return "Field '" + std::string(fieldName) + "' cannot be parsed as float: '" + raw + "'";
    }
  }
  catch (...)
  {
    return "Field '" + std::string(fieldName) + "' cannot be parsed as float: '" + raw + "'";
  }
  return std::nullopt;
}

} // namespace

// =============================================================================

SpaceSeparatedStringReader::SpaceSeparatedStringReader(const std::string text, const std::vector<std::string> fieldNames, const bool lastTakesRest) noexcept
{
  // Tokens split on runs of ASCII whitespace, with where each one starts and ends.
  std::vector<std::string> tokens;
  std::vector<std::pair<std::uint64_t, std::uint64_t>> spans;
  try
  {
    const auto isSpace = [](char c)
    {
      return std::isspace(static_cast<unsigned char>(c)) != 0;
    };
    std::uint64_t i = 0;
    while (i < text.size())
    {
      while (i < text.size() && isSpace(text[i]))
      {
        ++i;
      }
      const std::uint64_t start = i;
      while (i < text.size() && !isSpace(text[i]))
      {
        ++i;
      }
      if (i > start)
      {
        tokens.push_back(text.substr(start, i - start));
        spans.emplace_back(start, i);
      }
    }
    if (lastTakesRest && !fieldNames.empty() && tokens.size() > fieldNames.size())
    {
      const std::uint64_t last = fieldNames.size() - 1;
      tokens[last]             = text.substr(spans[last].first, spans.back().second - spans[last].first);
      tokens.resize(fieldNames.size());
    }
  }
  catch (...)
  {
    // std::string allocation only; leave the tokens as far as they got.
  }

  if (tokens.size() != fieldNames.size())
  {
    arityError_ = "Expected " + std::to_string(fieldNames.size()) + " value(s), got " + std::to_string(tokens.size());
    return;
  }

  for (std::uint64_t i = 0; i < fieldNames.size(); ++i)
  {
    values_.emplace(fieldNames[i], tokens[i]);
  }
}

std::string_view SpaceSeparatedStringReader::getMimeType() const
{
  return "text/x-space-separated";
}

const std::string* SpaceSeparatedStringReader::findField(const std::string_view fieldName) const noexcept
{
  const auto it = values_.find(std::string(fieldName));
  return it != values_.end() ? &it->second : nullptr;
}

// -----------------------------------------------------------------------------
// Presence / null
// -----------------------------------------------------------------------------

std::optional<std::string> SpaceSeparatedStringReader::hasField(const std::string_view fieldName) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  if (!findField(fieldName))
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  return std::nullopt;
}

std::optional<std::string> SpaceSeparatedStringReader::isNullField(const std::string_view fieldName) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  if (!findField(fieldName))
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  // A present token is never null.
  return "Field '" + std::string(fieldName) + "' is not null";
}

// -----------------------------------------------------------------------------
// Signed integers
// -----------------------------------------------------------------------------

std::optional<std::string> SpaceSeparatedStringReader::getInt8Field(const std::string_view fieldName, std::optional<int8_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  const auto* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }
  return parseSignedInt(fieldName, *raw, value);
}

std::optional<std::string> SpaceSeparatedStringReader::getInt16Field(const std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  const auto* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }
  return parseSignedInt(fieldName, *raw, value);
}

std::optional<std::string> SpaceSeparatedStringReader::getInt32Field(const std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  const auto* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }
  return parseSignedInt(fieldName, *raw, value);
}

std::optional<std::string> SpaceSeparatedStringReader::getInt64Field(const std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  const auto* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }
  return parseSignedInt(fieldName, *raw, value);
}

// -----------------------------------------------------------------------------
// Unsigned integers
// -----------------------------------------------------------------------------

std::optional<std::string> SpaceSeparatedStringReader::getUInt8Field(const std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  const auto* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }
  return parseUnsignedInt(fieldName, *raw, value);
}

std::optional<std::string> SpaceSeparatedStringReader::getUInt16Field(const std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  const auto* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }
  return parseUnsignedInt(fieldName, *raw, value);
}

std::optional<std::string> SpaceSeparatedStringReader::getUInt32Field(const std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  const auto* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }
  return parseUnsignedInt(fieldName, *raw, value);
}

std::optional<std::string> SpaceSeparatedStringReader::getUInt64Field(const std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  const auto* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }
  return parseUnsignedInt(fieldName, *raw, value);
}

// -----------------------------------------------------------------------------
// String
// -----------------------------------------------------------------------------

std::optional<std::string> SpaceSeparatedStringReader::isStringField(const std::string_view fieldName) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  if (!findField(fieldName))
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  return std::nullopt; // every token is a string
}

std::optional<std::string> SpaceSeparatedStringReader::getStringField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  const auto* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }
  value = *raw;
  return std::nullopt;
}

// -----------------------------------------------------------------------------
// Bool
// -----------------------------------------------------------------------------

std::optional<std::string> SpaceSeparatedStringReader::isBoolField(const std::string_view fieldName) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  const auto* raw = findField(fieldName);
  if (!raw)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  if (*raw == "1" || *raw == "0" || *raw == "true" || *raw == "false")
  {
    return std::nullopt;
  }
  return "Field '" + std::string(fieldName) + "' is not a boolean";
}

std::optional<std::string> SpaceSeparatedStringReader::getBoolField(const std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  const auto* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }
  if (*raw == "1" || *raw == "true")
  {
    value = true;
    return std::nullopt;
  }
  if (*raw == "0" || *raw == "false")
  {
    value = false;
    return std::nullopt;
  }
  return "Field '" + std::string(fieldName) + "' cannot be parsed as bool: '" + *raw + "'";
}

// -----------------------------------------------------------------------------
// Floats
// -----------------------------------------------------------------------------

std::optional<std::string> SpaceSeparatedStringReader::getF64Field(const std::string_view fieldName, std::optional<double>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  const auto* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }
  double tmp{};
  if (auto err = parseDouble(fieldName, *raw, tmp))
  {
    return err;
  }
  value = tmp;
  return std::nullopt;
}

std::optional<std::string> SpaceSeparatedStringReader::getF32Field(const std::string_view fieldName, std::optional<float>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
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

// -----------------------------------------------------------------------------
// Arrays / nested objects — not supported by a flat token list
// -----------------------------------------------------------------------------

std::optional<std::string> SpaceSeparatedStringReader::isArrayField(const std::string_view fieldName) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  return "Field '" + std::string(fieldName) + "': arrays are not supported by SpaceSeparatedStringReader";
}

std::optional<std::string> SpaceSeparatedStringReader::getArrayFieldSize(const std::string_view fieldName, std::uint64_t& /*size*/) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  return "Field '" + std::string(fieldName) + "': arrays are not supported by SpaceSeparatedStringReader";
}

std::unique_ptr<IDataReader> SpaceSeparatedStringReader::getArrayFieldElement(std::string_view /*fieldName*/, std::uint64_t /*index*/) const noexcept
{
  return nullptr;
}

std::optional<std::string> SpaceSeparatedStringReader::isNestedObjectField(const std::string_view fieldName) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  return "Field '" + std::string(fieldName) + "': nested objects are not supported by SpaceSeparatedStringReader";
}

std::unique_ptr<IDataReader> SpaceSeparatedStringReader::getNestedObjectField(std::string_view /*fieldName*/) const noexcept
{
  return nullptr;
}

// -----------------------------------------------------------------------------
// Raw JSON — forward the bound token as-is
// -----------------------------------------------------------------------------

std::optional<std::string> SpaceSeparatedStringReader::getRawJsonField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }
  const auto* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }
  value = *raw;
  return std::nullopt;
}

} // namespace boxpp
