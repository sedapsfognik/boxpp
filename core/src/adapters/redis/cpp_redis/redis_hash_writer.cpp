#include <boxpp/adapters/redis/cpp_redis/redis_hash_writer.hpp>

#include <string>
#include <vector>

namespace boxpp
{

RedisHashWriter::RedisHashWriter(cpp_redis::client& client, std::string key) noexcept
  : client_(client), key_(std::move(key))
{
}

std::string_view RedisHashWriter::getMimeType() const
{
  return "application/x-redis-hash";
}

std::optional<int64_t> RedisHashWriter::commit()
{
  if (fields_.empty())
    return std::nullopt;

  std::vector<std::pair<std::string, std::string>> pairs(fields_.begin(), fields_.end());

  try
  {
    client_.hmset(key_, std::move(pairs));
    client_.sync_commit();
  }
  catch (...)
  {
    // Connection errors are swallowed — no row-ID to return regardless.
  }

  return std::nullopt;
}

// ---------------------------------------------------------------------------
// Signed integers
// ---------------------------------------------------------------------------

std::optional<std::string> RedisHashWriter::setInt8Field(std::string_view fieldName, int8_t value)
{
  fields_[std::string(fieldName)] = std::to_string(static_cast<int>(value));
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setInt16Field(std::string_view fieldName, int16_t value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setInt32Field(std::string_view fieldName, int32_t value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setInt64Field(std::string_view fieldName, int64_t value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

// ---------------------------------------------------------------------------
// Unsigned integers
// ---------------------------------------------------------------------------

std::optional<std::string> RedisHashWriter::setUInt8Field(std::string_view fieldName, uint8_t value)
{
  fields_[std::string(fieldName)] = std::to_string(static_cast<unsigned>(value));
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setUInt16Field(std::string_view fieldName, uint16_t value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setUInt32Field(std::string_view fieldName, uint32_t value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setUInt64Field(std::string_view fieldName, uint64_t value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

// ---------------------------------------------------------------------------
// String / bool / float
// ---------------------------------------------------------------------------

std::optional<std::string> RedisHashWriter::setStringField(std::string_view fieldName, const std::string& value)
{
  // cpp_redis HMSET hangs when a value is an empty bulk string (malformed RESP).
  // Store a single SOH sentinel ('\x01') to represent the empty string.
  fields_[std::string(fieldName)] = value.empty() ? "\x01" : value;
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setBoolField(std::string_view fieldName, bool value)
{
  fields_[std::string(fieldName)] = value ? "1" : "0";
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setF32Field(std::string_view fieldName, float value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setF64Field(std::string_view fieldName, double value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setRawJsonField(std::string_view fieldName, const std::string& jsonStr)
{
  fields_[std::string(fieldName)] = jsonStr;
  return std::nullopt;
}

} // namespace boxpp
