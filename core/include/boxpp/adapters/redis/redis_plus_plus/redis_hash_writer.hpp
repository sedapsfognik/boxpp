#pragma once

#include <boxpp/adapters/data_writer.hpp>

#include <sw/redis++/redis++.h>

#include <string>
#include <unordered_map>

namespace boxpp
{

/// IDataWriter that accumulates field-value pairs and writes them to a Redis
/// hash via HSET on commit().
///
/// All scalar types are serialised to their string representation:
///   - integers  : std::to_string()
///   - float/double : std::to_string()  (use setRawJsonField for custom precision)
///   - bool      : "1" / "0"
///   - string    : stored as-is
///
/// Nested objects and arrays are not supported by flat Redis hashes.
///
/// commit() fires HSET synchronously and returns std::nullopt (Redis has no
/// auto-increment ID concept); a Redis error is thrown as sw::redis::Error. The
/// constructor and all set methods never throw.
///
/// Usage:
///   sw::redis::Redis& redis = cacheRedis().getClient();   // or any sw::redis::Redis
///   boxpp::RedisHashWriter writer(redis, "player:123");
///   writer.setInt64Field("player_id", 42);
///   writer.setF64Field("percent", 0.75);
///   writer.commit(); // HSET player:123 player_id 42 percent 0.75
class RedisHashWriter : public IDataWriter
{
public:
  /// @p redis is the connection pool; @p key is the Redis hash key.
  RedisHashWriter(sw::redis::Redis& redis, std::string key) noexcept;

  std::string_view getMimeType() const override;

  /// Writes all accumulated fields to Redis via HSET (synchronous).
  /// Returns std::nullopt always — Redis HSET carries no row-ID.
  /// Throws sw::redis::Error when Redis rejects the write or is unreachable.
  std::optional<int64_t> commit() override;

  std::optional<std::string> setInt8Field(std::string_view fieldName, int8_t value) override;
  std::optional<std::string> setInt16Field(std::string_view fieldName, int16_t value) override;
  std::optional<std::string> setInt32Field(std::string_view fieldName, int32_t value) override;
  std::optional<std::string> setInt64Field(std::string_view fieldName, int64_t value) override;

  std::optional<std::string> setUInt8Field(std::string_view fieldName, uint8_t value) override;
  std::optional<std::string> setUInt16Field(std::string_view fieldName, uint16_t value) override;
  std::optional<std::string> setUInt32Field(std::string_view fieldName, uint32_t value) override;
  std::optional<std::string> setUInt64Field(std::string_view fieldName, uint64_t value) override;

  std::optional<std::string> setStringField(std::string_view fieldName, const std::string& value) override;
  std::optional<std::string> setBoolField(std::string_view fieldName, bool value) override;
  std::optional<std::string> setF32Field(std::string_view fieldName, float value) override;
  std::optional<std::string> setF64Field(std::string_view fieldName, double value) override;

  std::optional<std::string> setRawJsonField(std::string_view fieldName, const std::string& jsonStr) override;

private:
  sw::redis::Redis& redis_;
  std::string key_;
  std::unordered_map<std::string, std::string> fields_;
};

} // namespace boxpp
