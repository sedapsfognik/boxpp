#include <boxpp/adapters/redis/cpp_redis/redis_hash_reader.hpp>

#include <charconv>
#include <limits>
#include <string>
#include <vector>

namespace boxpp
{

namespace
{

template<typename T>
std::optional<std::string> parseSignedInt(std::string_view fieldName, const std::string& raw, std::optional<T>& out) noexcept
{
  int64_t tmp{};
  auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), tmp);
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
  auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), tmp);
  if (ec != std::errc{} || ptr != raw.data() + raw.size())
  {
    return "Field '" + std::string(fieldName) + "' cannot be parsed as integer: '" + raw + "'";
  }
  out = tmp;
  return std::nullopt;
}

template<typename T>
std::optional<std::string> parseUnsignedInt(std::string_view fieldName, const std::string& raw, std::optional<T>& out) noexcept
{
  uint64_t tmp{};
  auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), tmp);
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
  auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), tmp);
  if (ec != std::errc{} || ptr != raw.data() + raw.size())
  {
    return "Field '" + std::string(fieldName) + "' cannot be parsed as unsigned integer: '" + raw + "'";
  }
  out = tmp;
  return std::nullopt;
}

std::optional<std::string> parseDouble(std::string_view fieldName, const std::string& raw, double& out) noexcept
{
  try
  {
    size_t pos{};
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

RedisHashReader::RedisHashReader(cpp_redis::client& client, std::string key) noexcept : key_(std::move(key))
{
  try
  {
    auto future = client.hgetall(key_);
    client.sync_commit();
    const auto& reply = future.get();

    if (reply.is_error())
    {
      connectionError_ = "HGETALL " + key_ + " failed: " + reply.as_string();
      return;
    }
    if (reply.is_null())
    {
      connectionError_ = "HGETALL " + key_ + ": key does not exist";
      return;
    }
    if (!reply.is_array())
    {
      connectionError_ = "HGETALL " + key_ + " returned unexpected reply type";
      return;
    }

    const auto& arr = reply.as_array();
    // Modern Redis returns an empty array (not null) for non-existent keys.
    if (arr.empty())
    {
      connectionError_ = "HGETALL " + key_ + ": key does not exist";
      return;
    }
    // HGETALL returns a flat array: [field1, value1, field2, value2, ...]
    for (std::size_t i = 0; i + 1 < arr.size(); i += 2)
    {
      hash_.emplace(arr[i].as_string(), arr[i + 1].as_string());
    }
  }
  catch (const std::exception& e)
  {
    connectionError_ = "HGETALL " + key_ + " threw: " + e.what();
  }
  catch (...)
  {
    connectionError_ = "HGETALL " + key_ + " threw an unknown exception";
  }
}

std::string_view RedisHashReader::getMimeType() const
{
  return "application/x-redis-hash";
}

const std::string* RedisHashReader::findField(std::string_view fieldName) const noexcept
{
  auto it = hash_.find(std::string(fieldName));
  return it != hash_.end() ? &it->second : nullptr;
}

// -----------------------------------------------------------------------------
// Presence / null
// -----------------------------------------------------------------------------

std::optional<std::string> RedisHashReader::hasField(std::string_view fieldName) const noexcept
{
  if (connectionError_) return connectionError_;
  if (!findField(fieldName))
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  return std::nullopt;
}

std::optional<std::string> RedisHashReader::isNullField(std::string_view fieldName) const noexcept
{
  if (connectionError_) return connectionError_;
  const auto* val = findField(fieldName);
  if (!val)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  // Redis represents null by an absent key; a present empty string is not null.
  return "Field '" + std::string(fieldName) + "' is not null";
}

// -----------------------------------------------------------------------------
// Signed integers
// -----------------------------------------------------------------------------

std::optional<std::string> RedisHashReader::getInt8Field(std::string_view fieldName, std::optional<int8_t>& value) const noexcept
{
  if (connectionError_) return connectionError_;
  const auto* raw = findField(fieldName);
  if (!raw) { value = std::nullopt; return std::nullopt; }
  return parseSignedInt(fieldName, *raw, value);
}

std::optional<std::string> RedisHashReader::getInt16Field(std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  if (connectionError_) return connectionError_;
  const auto* raw = findField(fieldName);
  if (!raw) { value = std::nullopt; return std::nullopt; }
  return parseSignedInt(fieldName, *raw, value);
}

std::optional<std::string> RedisHashReader::getInt32Field(std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  if (connectionError_) return connectionError_;
  const auto* raw = findField(fieldName);
  if (!raw) { value = std::nullopt; return std::nullopt; }
  return parseSignedInt(fieldName, *raw, value);
}

std::optional<std::string> RedisHashReader::getInt64Field(std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  if (connectionError_) return connectionError_;
  const auto* raw = findField(fieldName);
  if (!raw) { value = std::nullopt; return std::nullopt; }
  return parseSignedInt(fieldName, *raw, value);
}

// -----------------------------------------------------------------------------
// Unsigned integers
// -----------------------------------------------------------------------------

std::optional<std::string> RedisHashReader::getUInt8Field(std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  if (connectionError_) return connectionError_;
  const auto* raw = findField(fieldName);
  if (!raw) { value = std::nullopt; return std::nullopt; }
  return parseUnsignedInt(fieldName, *raw, value);
}

std::optional<std::string> RedisHashReader::getUInt16Field(std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  if (connectionError_) return connectionError_;
  const auto* raw = findField(fieldName);
  if (!raw) { value = std::nullopt; return std::nullopt; }
  return parseUnsignedInt(fieldName, *raw, value);
}

std::optional<std::string> RedisHashReader::getUInt32Field(std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  if (connectionError_) return connectionError_;
  const auto* raw = findField(fieldName);
  if (!raw) { value = std::nullopt; return std::nullopt; }
  return parseUnsignedInt(fieldName, *raw, value);
}

std::optional<std::string> RedisHashReader::getUInt64Field(std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  if (connectionError_) return connectionError_;
  const auto* raw = findField(fieldName);
  if (!raw) { value = std::nullopt; return std::nullopt; }
  return parseUnsignedInt(fieldName, *raw, value);
}

// -----------------------------------------------------------------------------
// String
// -----------------------------------------------------------------------------

std::optional<std::string> RedisHashReader::isStringField(std::string_view fieldName) const noexcept
{
  if (connectionError_) return connectionError_;
  if (!findField(fieldName))
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  return std::nullopt; // every value in a Redis hash is a string
}

std::optional<std::string> RedisHashReader::getStringField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  if (connectionError_) return connectionError_;
  const auto* raw = findField(fieldName);
  if (!raw) { value = std::nullopt; return std::nullopt; }
  // Decode the empty-string sentinel written by RedisHashWriter.
  value = (*raw == "\x01") ? "" : *raw;
  return std::nullopt;
}

// -----------------------------------------------------------------------------
// Bool
// -----------------------------------------------------------------------------

std::optional<std::string> RedisHashReader::isBoolField(std::string_view fieldName) const noexcept
{
  if (connectionError_) return connectionError_;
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

std::optional<std::string> RedisHashReader::getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  if (connectionError_) return connectionError_;
  const auto* raw = findField(fieldName);
  if (!raw) { value = std::nullopt; return std::nullopt; }
  if (*raw == "1" || *raw == "true")  { value = true;  return std::nullopt; }
  if (*raw == "0" || *raw == "false") { value = false; return std::nullopt; }
  return "Field '" + std::string(fieldName) + "' cannot be parsed as bool: '" + *raw + "'";
}

// -----------------------------------------------------------------------------
// Floats
// -----------------------------------------------------------------------------

std::optional<std::string> RedisHashReader::getF64Field(std::string_view fieldName, std::optional<double>& value) const noexcept
{
  if (connectionError_) return connectionError_;
  const auto* raw = findField(fieldName);
  if (!raw) { value = std::nullopt; return std::nullopt; }
  double tmp{};
  if (auto err = parseDouble(fieldName, *raw, tmp))
  {
    return err;
  }
  value = tmp;
  return std::nullopt;
}

std::optional<std::string> RedisHashReader::getF32Field(std::string_view fieldName, std::optional<float>& value) const noexcept
{
  if (connectionError_) return connectionError_;
  std::optional<double> tmp;
  if (auto err = getF64Field(fieldName, tmp))
  {
    return err;
  }
  if (!tmp.has_value()) { value = std::nullopt; return std::nullopt; }
  if (*tmp < -static_cast<double>(std::numeric_limits<float>::max()) ||
      *tmp >  static_cast<double>(std::numeric_limits<float>::max()))
  {
    return "Field '" + std::string(fieldName) + "' value out of range for float";
  }
  value = static_cast<float>(*tmp);
  return std::nullopt;
}

// -----------------------------------------------------------------------------
// Arrays / nested objects — not supported by flat Redis hashes
// -----------------------------------------------------------------------------

std::optional<std::string> RedisHashReader::isArrayField(std::string_view fieldName) const noexcept
{
  if (connectionError_) return connectionError_;
  return "Field '" + std::string(fieldName) + "': arrays are not supported by RedisHashReader";
}

std::optional<std::string> RedisHashReader::getArrayFieldSize(std::string_view fieldName, size_t& /*size*/) const noexcept
{
  if (connectionError_) return connectionError_;
  return "Field '" + std::string(fieldName) + "': arrays are not supported by RedisHashReader";
}

std::unique_ptr<IDataReader> RedisHashReader::getArrayFieldElement(std::string_view /*fieldName*/, size_t /*index*/) const noexcept
{
  return nullptr;
}

std::optional<std::string> RedisHashReader::isNestedObjectField(std::string_view fieldName) const noexcept
{
  if (connectionError_) return connectionError_;
  return "Field '" + std::string(fieldName) + "': nested objects are not supported by RedisHashReader";
}

std::unique_ptr<IDataReader> RedisHashReader::getNestedObjectField(std::string_view /*fieldName*/) const noexcept
{
  return nullptr;
}

// -----------------------------------------------------------------------------
// Raw JSON — forward the stored string as-is
// -----------------------------------------------------------------------------

std::optional<std::string> RedisHashReader::getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  if (connectionError_) return connectionError_;
  const auto* raw = findField(fieldName);
  if (!raw) { value = std::nullopt; return std::nullopt; }
  value = *raw;
  return std::nullopt;
}

} // namespace boxpp
