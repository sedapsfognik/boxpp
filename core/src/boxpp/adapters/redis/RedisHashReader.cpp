#include <charconv>
#include <cstdint>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

#include <boxpp/adapters/detail/FieldTextNumber.hpp>
#include <boxpp/adapters/redis/RedisHashReader.hpp>

namespace boxpp
{

// =============================================================================

RedisHashReader::RedisHashReader(sw::redis::Redis& redis, std::string key) noexcept : key_(std::move(key))
{
  try // nothrow: redis++
  {
    redis.hgetall(key_, std::inserter(hash_, hash_.end()));
    // Redis deletes a hash with its last field: an empty reply is a missing key.
    if (hash_.empty())
    {
      connectionError_ = "HGETALL " + key_ + ": key does not exist";
    }
  }
  catch (const std::exception& exception)
  {
    connectionError_ = "HGETALL " + key_ + " failed: " + exception.what();
  }
}

std::string_view RedisHashReader::getMimeType() const noexcept
{
  return "application/x-redis-hash";
}

const std::string* RedisHashReader::findField(const std::string_view fieldName) const noexcept
{
  const auto it = hash_.find(std::string(fieldName));
  return it != hash_.end() ? &it->second : nullptr;
}

// -----------------------------------------------------------------------------
// Presence / null
// -----------------------------------------------------------------------------

std::optional<std::string> RedisHashReader::hasField(const std::string_view fieldName) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
  }

  if (!findField(fieldName))
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  return std::nullopt;
}

std::optional<std::string> RedisHashReader::isNullField(const std::string_view fieldName) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
  }

  const std::string* field = findField(fieldName);
  if (!field)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  // Redis represents null by an absent key; a present empty string is not null.
  return "Field '" + std::string(fieldName) + "' is not null";
}

// -----------------------------------------------------------------------------
// Signed integers
// -----------------------------------------------------------------------------

std::optional<std::string> RedisHashReader::getInt8Field(const std::string_view fieldName, std::optional<int8_t>& value) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
  }

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
}

std::optional<std::string> RedisHashReader::getInt16Field(const std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
  }

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
}

std::optional<std::string> RedisHashReader::getInt32Field(const std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
  }

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
}

std::optional<std::string> RedisHashReader::getInt64Field(const std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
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

std::optional<std::string> RedisHashReader::getUInt8Field(const std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
  }

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
}

std::optional<std::string> RedisHashReader::getUInt16Field(const std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
  }

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
}

std::optional<std::string> RedisHashReader::getUInt32Field(const std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
  }

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return detail::numberFromFieldText(fieldName, *raw, value);
}

std::optional<std::string> RedisHashReader::getUInt64Field(const std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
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

std::optional<std::string> RedisHashReader::isStringField(const std::string_view fieldName) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
  }

  if (!findField(fieldName))
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  return std::nullopt; // every value in a Redis hash is a string
}

std::optional<std::string> RedisHashReader::getStringField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
  }

  const std::string* raw = findField(fieldName);
  if (!raw)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  // An empty string is stored as is. Hashes written by the cpp_redis-based
  // writer hold a \x01 sentinel for it instead (its HMSET hung on empty values).
  value = (*raw == "\x01") ? "" : *raw;
  return std::nullopt;
}

// -----------------------------------------------------------------------------
// Bool
// -----------------------------------------------------------------------------

std::optional<std::string> RedisHashReader::isBoolField(const std::string_view fieldName) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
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

std::optional<std::string> RedisHashReader::getBoolField(const std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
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

std::optional<std::string> RedisHashReader::getF64Field(const std::string_view fieldName, std::optional<double>& value) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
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

std::optional<std::string> RedisHashReader::getF32Field(const std::string_view fieldName, std::optional<float>& value) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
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
// Arrays / nested objects — not supported by flat Redis hashes
// -----------------------------------------------------------------------------

std::optional<std::string> RedisHashReader::isArrayField(const std::string_view fieldName) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
  }

  return "Field '" + std::string(fieldName) + "': arrays are not supported by RedisHashReader";
}

std::optional<std::string> RedisHashReader::getArrayFieldSize(const std::string_view fieldName, std::uint64_t& /*size*/) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
  }

  return "Field '" + std::string(fieldName) + "': arrays are not supported by RedisHashReader";
}

std::unique_ptr<DataReader> RedisHashReader::getArrayFieldElement(std::string_view /*fieldName*/, std::uint64_t /*index*/) const noexcept
{
  return nullptr;
}

std::optional<std::string> RedisHashReader::isNestedObjectField(const std::string_view fieldName) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
  }

  return "Field '" + std::string(fieldName) + "': nested objects are not supported by RedisHashReader";
}

std::unique_ptr<DataReader> RedisHashReader::getNestedObjectField(std::string_view /*fieldName*/) const noexcept
{
  return nullptr;
}

// -----------------------------------------------------------------------------
// Raw JSON — forward the stored string as-is
// -----------------------------------------------------------------------------

std::optional<std::string> RedisHashReader::getRawJsonField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  if (connectionError_)
  {
    return connectionError_;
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
