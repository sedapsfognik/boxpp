#include <cctype>
#include <charconv>
#include <cstdint>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/detail/FieldTextNumber.hpp>
#include <boxpp/adapters/text/SpaceSeparatedStringReader.hpp>

namespace boxpp
{

namespace
{

bool isSpace(const char character) noexcept
{
  return std::isspace(static_cast<unsigned char>(character)) != 0;
}

// The tokens of `text`, split on runs of ASCII whitespace: views into `text`.
std::vector<std::string_view> tokensOf(const std::string_view text) noexcept
{
  std::vector<std::string_view> tokens;
  std::uint64_t position = 0;
  while (position < text.size())
  {
    while (position < text.size() && isSpace(charAt(text, position)))
    {
      ++position;
    }

    const std::uint64_t start = position;
    while (position < text.size() && !isSpace(charAt(text, position)))
    {
      ++position;
    }

    if (position > start)
    {
      tokens.push_back(slice(text, start, position - start));
    }
  }

  return tokens;
}

// Where `token` (a view into `text`) starts in `text`.
std::uint64_t offsetIn(const std::string_view text, const std::string_view token) noexcept
{
  return static_cast<std::uint64_t>(token.data() - text.data());
}

} // namespace

SpaceSeparatedStringReader::SpaceSeparatedStringReader(const std::string text, const std::vector<std::string> fieldNames, const bool lastTakesRest) noexcept
{
  std::vector<std::string_view> tokens = tokensOf(text);
  // The last field takes the rest of the line: from its token's start to the last token's end.
  if (lastTakesRest && !fieldNames.empty() && tokens.size() > fieldNames.size())
  {
    const std::string_view* const lastToken = lastOf(tokens);
    std::string_view* const lastField       = elementAt(tokens, fieldNames.size() - 1);
    if (lastToken != nullptr && lastField != nullptr)
    {
      const std::uint64_t start = offsetIn(text, *lastField);
      const std::uint64_t end   = offsetIn(text, *lastToken) + lastToken->size();
      *lastField                = slice(text, start, end - start);
    }

    tokens.resize(fieldNames.size());
  }

  if (tokens.size() != fieldNames.size())
  {
    arityError_ = "Expected " + std::to_string(fieldNames.size()) + " value(s), got " + std::to_string(tokens.size());
    return;
  }

  for (std::uint64_t index = 0; index < fieldNames.size(); ++index)
  {
    values_.emplace(fieldNames.at(index), std::string(tokens.at(index)));
  }
}

std::string_view SpaceSeparatedStringReader::getMimeType() const noexcept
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

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
}

std::optional<std::string> SpaceSeparatedStringReader::getInt16Field(const std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
}

std::optional<std::string> SpaceSeparatedStringReader::getInt32Field(const std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
}

std::optional<std::string> SpaceSeparatedStringReader::getInt64Field(const std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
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

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
}

std::optional<std::string> SpaceSeparatedStringReader::getUInt16Field(const std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
}

std::optional<std::string> SpaceSeparatedStringReader::getUInt32Field(const std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
}

std::optional<std::string> SpaceSeparatedStringReader::getUInt64Field(const std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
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

  const std::string* raw = findField(fieldName);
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

  const std::string* raw = findField(fieldName);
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

  const std::string* raw = findField(fieldName);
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

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  double number{};
  if (const std::optional<std::string> error = detail::numberFromFieldText(fieldName, *raw, number))
  {
    return error;
  }

  value = number;
  return std::nullopt;
}

std::optional<std::string> SpaceSeparatedStringReader::getF32Field(const std::string_view fieldName, std::optional<float>& value) const noexcept
{
  if (arityError_)
  {
    return arityError_;
  }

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

std::unique_ptr<DataReader> SpaceSeparatedStringReader::getArrayFieldElement(std::string_view /*fieldName*/, std::uint64_t /*index*/) const noexcept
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

std::unique_ptr<DataReader> SpaceSeparatedStringReader::getNestedObjectField(std::string_view /*fieldName*/) const noexcept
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

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  value = *raw;
  return std::nullopt;
}

} // namespace boxpp
