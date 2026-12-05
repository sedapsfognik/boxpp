#include <boxpp/adapters/redis/redis_plus_plus/redis_hash_writer.hpp>

#include <string>
#include <vector>

namespace boxpp
{

RedisHashWriter::RedisHashWriter(sw::redis::Redis& redis, std::string key) noexcept
  : redis_(redis), key_(std::move(key))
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

  redis_.hset(key_, fields_.begin(), fields_.end());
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
  fields_[std::string(fieldName)] = value;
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
