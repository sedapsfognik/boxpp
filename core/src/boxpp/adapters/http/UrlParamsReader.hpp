#pragma once

#include <map>
#include <string>

#include <boxpp/adapters/IDataReader.hpp>

namespace boxpp
{

// Usage:
//   UrlParamsReader reader("/balance/{playerId}", "/balance/123", "currency=USD");
//   std::optional<int64_t> playerId;
//   reader.getInt64Field("playerId", playerId);  // playerId == 123
class UrlParamsReader : public IDataReader
{
private:
  mutable std::map<std::string, std::string> params_;
  mutable bool parsed_{false};
  mutable bool parseOk_{true};
  mutable std::string parseError_{};
  std::string raw_;
  std::string pathPattern_;
  std::string actualPath_;

  void parseQueryString() const noexcept;
  void parsePathParams() const noexcept;
  std::string urlDecode(std::string_view text) const noexcept;

public:
  explicit UrlParamsReader(const std::string& queryString) noexcept;
  explicit UrlParamsReader(const std::map<std::string, std::string>& params) noexcept;
  UrlParamsReader(const std::string& pathPattern, const std::string& actualPath, const std::string& queryString = "") noexcept;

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
  std::unique_ptr<IDataReader> getArrayFieldElement(std::string_view fieldName, std::uint64_t index) const noexcept override;
  std::optional<std::string> isNestedObjectField(std::string_view fieldName) const noexcept override;
  std::unique_ptr<IDataReader> getNestedObjectField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override;
};

} // namespace boxpp
