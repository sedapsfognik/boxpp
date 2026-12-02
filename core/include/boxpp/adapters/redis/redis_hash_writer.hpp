#pragma once

#include <boxpp/adapters/data_writer.hpp>

#include <cpp_redis/cpp_redis>

#include <string>
#include <unordered_map>

namespace boxpp
{

/// IDataWriter that accumulates field-value pairs and writes them to a Redis
/// hash via HMSET on commit().
///
/// All scalar types are serialised to their string representation:
///   - integers  : std::to_string()
///   - float/double : std::to_string()  (use setRawJsonField for custom precision)
///   - bool      : "1" / "0"
///   - string    : stored as-is
///
/// Nested objects and arrays are not supported by flat Redis hashes.
///
/// commit() fires HMSET synchronously and returns std::nullopt regardless of
/// success or failure (Redis has no auto-increment ID concept).  The constructor
/// and all set methods never throw.
///
/// Usage:
///   cpp_redis::client client;
///   client.connect(host, port);
///   boxpp::RedisHashWriter writer(client, "player:123");
///   writer.setInt64Field("player_id", 42);
///   writer.setF64Field("percent", 0.75);
///   writer.commit(); // HMSET player:123 player_id 42 percent 0.75
class RedisHashWriter : public IDataWriter
{
public:
  /// @p client must already be connected; key is the Redis hash key.
  RedisHashWriter(cpp_redis::client& client, std::string key) noexcept;

  std::string_view getMimeType() const override;

  /// Writes all accumulated fields to Redis via HMSET (synchronous).
  /// Returns std::nullopt always — Redis HMSET carries no row-ID.
  /// On connection failure the error is silently swallowed; check the
  /// Redis client's own error callbacks if needed.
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
  cpp_redis::client& client_;
  std::string key_;
  std::unordered_map<std::string, std::string> fields_;
};

} // namespace boxpp
