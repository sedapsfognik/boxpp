#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <string_view>

namespace boxpp
{

class IDataWriter
{
public:
  virtual ~IDataWriter() noexcept = default;

  virtual std::string_view getMimeType() const = 0;
  virtual std::optional<int64_t> commit()      = 0;

  virtual std::optional<std::string> setInt8Field(std::string_view fieldName, int8_t value)   = 0;
  virtual std::optional<std::string> setInt16Field(std::string_view fieldName, int16_t value) = 0;
  virtual std::optional<std::string> setInt32Field(std::string_view fieldName, int32_t value) = 0;
  virtual std::optional<std::string> setInt64Field(std::string_view fieldName, int64_t value) = 0;

  virtual std::optional<std::string> setUInt8Field(std::string_view fieldName, uint8_t value)   = 0;
  virtual std::optional<std::string> setUInt16Field(std::string_view fieldName, uint16_t value) = 0;
  virtual std::optional<std::string> setUInt32Field(std::string_view fieldName, uint32_t value) = 0;
  virtual std::optional<std::string> setUInt64Field(std::string_view fieldName, uint64_t value) = 0;

  virtual std::optional<std::string> setStringField(std::string_view fieldName, const std::string& value) = 0;

  virtual std::optional<std::string> setBoolField(std::string_view fieldName, bool value) = 0;

  virtual std::optional<std::string> setF32Field(std::string_view fieldName, float value)  = 0;
  virtual std::optional<std::string> setF64Field(std::string_view fieldName, double value) = 0;

  virtual std::optional<std::string> setRawJsonField(std::string_view fieldName, const std::string& jsonStr) = 0;
};

template<typename Model, typename Writer>
struct ModelWriterBinding;

} // namespace boxpp
