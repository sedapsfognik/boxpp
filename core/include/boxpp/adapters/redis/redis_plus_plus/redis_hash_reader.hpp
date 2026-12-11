#pragma once

#include <string>

#include <boxpp/adapters/data_reader.hpp>
#include <sw/redis++/redis++.h>

#include <unordered_map>

namespace boxpp
{

/// IDataReader over a Redis hash (HGETALL) identified by a key.
///
/// The constructor performs a synchronous HGETALL and stores the resulting
/// key→value map.  All values are strings; numeric and boolean types are
/// coerced on demand.  Nested objects and arrays are not supported by flat
/// Redis hashes and always return an error.
///
/// If the HGETALL call fails (Redis error or unexpected reply type) the
/// constructor records the error internally and every subsequent read-method
/// call returns that error string.  The constructor itself never throws.
///
/// Usage:
///   sw::redis::Redis& redis = cacheRedis().getClient();   // or any sw::redis::Redis
///   boxpp::RedisHashReader reader(redis, "player:123");
///   auto [model, err] = SomeValidator::create(reader);
class RedisHashReader : public IDataReader
{
public:
  /// Performs HGETALL synchronously on @p key using @p redis.
  /// Never throws; on failure every field-read method returns an error string.
  RedisHashReader(sw::redis::Redis& redis, std::string key) noexcept;

  std::string_view getMimeType() const noexcept override;

  std::optional<std::string> hasField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> isNullField(std::string_view fieldName) const noexcept override;

  std::optional<std::string> getInt8Field(std::string_view fieldName, std::optional<int8_t>& value) const noexcept override;
  std::optional<std::string> getInt16Field(std::string_view fieldName, std::optional<int16_t>& value) const noexcept override;
  std::optional<std::string> getInt32Field(std::string_view fieldName, std::optional<int32_t>& value) const noexcept override;
  std::optional<std::string> getInt64Field(std::string_view fieldName, std::optional<int64_t>& value) const noexcept override;

  std::optional<std::string> getUInt8Field(std::string_view fieldName, std::optional<uint8_t>& value) const noexcept override;
  std::optional<std::string> getUInt16Field(std::string_view fieldName, std::optional<uint16_t>& value) const noexcept override;
  std::optional<std::string> getUInt32Field(std::string_view fieldName, std::optional<uint32_t>& value) const noexcept override;
  std::optional<std::string> getUInt64Field(std::string_view fieldName, std::optional<uint64_t>& value) const noexcept override;

  std::optional<std::string> isStringField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getStringField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override;

  std::optional<std::string> isBoolField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept override;

  std::optional<std::string> getF32Field(std::string_view fieldName, std::optional<float>& value) const noexcept override;
  std::optional<std::string> getF64Field(std::string_view fieldName, std::optional<double>& value) const noexcept override;

  /// Redis hashes are flat — arrays are not supported.
  std::optional<std::string> isArrayField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getArrayFieldSize(std::string_view fieldName, std::uint64_t& size) const noexcept override;
  std::unique_ptr<IDataReader> getArrayFieldElement(std::string_view fieldName, std::uint64_t index) const noexcept override;

  /// Redis hashes are flat — nested objects are not supported.
  std::optional<std::string> isNestedObjectField(std::string_view fieldName) const noexcept override;
  std::unique_ptr<IDataReader> getNestedObjectField(std::string_view fieldName) const noexcept override;

  std::optional<std::string> getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override;

private:
  std::string key_;
  std::optional<std::string> connectionError_; ///< Set when HGETALL fails.
  std::unordered_map<std::string, std::string> hash_;

  /// Returns a pointer to the raw string value or nullptr if the field is absent.
  const std::string* findField(std::string_view fieldName) const noexcept;
};

} // namespace boxpp
