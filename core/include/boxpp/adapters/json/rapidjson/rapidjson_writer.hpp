#pragma once

#include <boxpp/adapters/data_writer.hpp>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

namespace boxpp
{

// Usage:
//   rapidjson::Document doc;
//   RapidJsonWriter writer(doc);
//   writer.setStringField("name", "John");
class RapidJsonWriter : public IDataWriter
{
public:
  explicit RapidJsonWriter(rapidjson::Document& doc) noexcept;

  std::string_view getMimeType() const noexcept override;
  CommitResult commit() noexcept override;

  std::optional<std::string> setInt8Field(std::string_view fieldName, int8_t value) noexcept override;
  std::optional<std::string> setInt16Field(std::string_view fieldName, int16_t value) noexcept override;
  std::optional<std::string> setInt32Field(std::string_view fieldName, int32_t value) noexcept override;
  std::optional<std::string> setInt64Field(std::string_view fieldName, int64_t value) noexcept override;

  std::optional<std::string> setUInt8Field(std::string_view fieldName, uint8_t value) noexcept override;
  std::optional<std::string> setUInt16Field(std::string_view fieldName, uint16_t value) noexcept override;
  std::optional<std::string> setUInt32Field(std::string_view fieldName, uint32_t value) noexcept override;
  std::optional<std::string> setUInt64Field(std::string_view fieldName, uint64_t value) noexcept override;

  std::optional<std::string> setStringField(std::string_view fieldName, const std::string& value) noexcept override;
  std::optional<std::string> setBoolField(std::string_view fieldName, bool value) noexcept override;

  std::optional<std::string> setF32Field(std::string_view fieldName, float value) noexcept override;
  std::optional<std::string> setF64Field(std::string_view fieldName, double value) noexcept override;

  std::optional<std::string> setRawJsonField(std::string_view fieldName, const std::string& jsonStr) noexcept override;

private:
  rapidjson::Document& doc_;
};

} // namespace boxpp
