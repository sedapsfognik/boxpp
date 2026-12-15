#pragma once

#include <string>
#include <vector>

#include <boxpp/adapters/DataReader.hpp>
#include <rapidjson/document.h>

namespace boxpp
{

// Usage:
//   RapidJsonReader reader("{\"name\":\"John\",\"age\":30}");
//   std::optional<std::string> name;
//   reader.getStringField("name", name);  // name == "John"
class RapidJsonReader : public DataReader
{
public:
  explicit RapidJsonReader(const rapidjson::Value& value) noexcept;
  explicit RapidJsonReader(const std::string& jsonText) noexcept;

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
  std::optional<std::string> isArrayField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getArrayFieldSize(std::string_view fieldName, std::uint64_t& size) const noexcept override;
  std::unique_ptr<DataReader> getArrayFieldElement(std::string_view fieldName, std::uint64_t index) const noexcept override;
  std::optional<std::string> isNestedObjectField(std::string_view fieldName) const noexcept override;
  std::unique_ptr<DataReader> getNestedObjectField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override;
  std::optional<std::string> unknownField(const std::vector<std::string_view>& known) const noexcept override;

private:
  const rapidjson::Value& getDoc() const noexcept;
  // The field of the parsed object, or nullptr (not parsed, not an object, or no such field).
  const rapidjson::Value* findField(std::string_view fieldName) const noexcept;

  mutable rapidjson::Document doc_;
  mutable bool parsed_{false};
  mutable bool parseOk_{true};
  mutable std::string parseError_{};
  std::string raw_;
};

} // namespace boxpp
