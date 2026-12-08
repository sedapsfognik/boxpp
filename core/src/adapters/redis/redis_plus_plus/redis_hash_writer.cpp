#include <cstdint>
#include <string>
#include <vector>

#include <boxpp/adapters/redis/redis_plus_plus/redis_hash_writer.hpp>

namespace boxpp
{

RedisHashWriter::RedisHashWriter(sw::redis::Redis& redis, std::string key) noexcept : redis_(redis), key_(std::move(key))
{
}

std::string_view RedisHashWriter::getMimeType() const
{
  return "application/x-redis-hash";
}

std::optional<int64_t> RedisHashWriter::commit()
{
  if (fields_.empty())
  {
    return std::nullopt;
  }

  redis_.hset(key_, fields_.begin(), fields_.end());
  return std::nullopt;
}

// ---------------------------------------------------------------------------
// Signed integers
// ---------------------------------------------------------------------------

std::optional<std::string> RedisHashWriter::setInt8Field(const std::string_view fieldName, const int8_t value)
{
  fields_[std::string(fieldName)] = std::to_string(static_cast<std::int32_t>(value));
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setInt16Field(const std::string_view fieldName, const int16_t value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setInt32Field(const std::string_view fieldName, const int32_t value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setInt64Field(const std::string_view fieldName, const int64_t value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

// ---------------------------------------------------------------------------
// Unsigned integers
// ---------------------------------------------------------------------------

std::optional<std::string> RedisHashWriter::setUInt8Field(const std::string_view fieldName, const uint8_t value)
{
  fields_[std::string(fieldName)] = std::to_string(static_cast<std::uint32_t>(value));
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setUInt16Field(const std::string_view fieldName, const uint16_t value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setUInt32Field(const std::string_view fieldName, const uint32_t value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setUInt64Field(const std::string_view fieldName, const uint64_t value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

// ---------------------------------------------------------------------------
// String / bool / float
// ---------------------------------------------------------------------------

std::optional<std::string> RedisHashWriter::setStringField(const std::string_view fieldName, const std::string& value)
{
  fields_[std::string(fieldName)] = value;
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setBoolField(const std::string_view fieldName, const bool value)
{
  fields_[std::string(fieldName)] = value ? "1" : "0";
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setF32Field(const std::string_view fieldName, const float value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setF64Field(const std::string_view fieldName, const double value)
{
  fields_[std::string(fieldName)] = std::to_string(value);
  return std::nullopt;
}

std::optional<std::string> RedisHashWriter::setRawJsonField(const std::string_view fieldName, const std::string& jsonStr)
{
  fields_[std::string(fieldName)] = jsonStr;
  return std::nullopt;
}

} // namespace boxpp
