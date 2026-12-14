#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/adapters/CommitResult.hpp>

#include <string_view>

namespace boxpp
{

/// What a generated validator writes a model into: one implementation per target (JSON,
/// protobuf, a database row…). commit() finishes the write.
class DataWriter
{
public:
  virtual ~DataWriter() noexcept = default;

  virtual std::string_view getMimeType() const noexcept = 0;
  virtual CommitResult commit() noexcept                = 0;

  virtual std::optional<std::string> setInt8Field(std::string_view fieldName, int8_t value) noexcept   = 0;
  virtual std::optional<std::string> setInt16Field(std::string_view fieldName, int16_t value) noexcept = 0;
  virtual std::optional<std::string> setInt32Field(std::string_view fieldName, int32_t value) noexcept = 0;
  virtual std::optional<std::string> setInt64Field(std::string_view fieldName, int64_t value) noexcept = 0;

  virtual std::optional<std::string> setUInt8Field(std::string_view fieldName, uint8_t value) noexcept   = 0;
  virtual std::optional<std::string> setUInt16Field(std::string_view fieldName, uint16_t value) noexcept = 0;
  virtual std::optional<std::string> setUInt32Field(std::string_view fieldName, uint32_t value) noexcept = 0;
  virtual std::optional<std::string> setUInt64Field(std::string_view fieldName, uint64_t value) noexcept = 0;

  virtual std::optional<std::string> setStringField(std::string_view fieldName, const std::string& value) noexcept = 0;

  virtual std::optional<std::string> setBoolField(std::string_view fieldName, bool value) noexcept = 0;

  virtual std::optional<std::string> setF32Field(std::string_view fieldName, float value) noexcept  = 0;
  virtual std::optional<std::string> setF64Field(std::string_view fieldName, double value) noexcept = 0;

  virtual std::optional<std::string> setRawJsonField(std::string_view fieldName, const std::string& jsonStr) noexcept = 0;
};

} // namespace boxpp
