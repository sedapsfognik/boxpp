#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <string_view>

namespace boxpp
{

/// What a generated validator reads a model from: one implementation per source (JSON,
/// protobuf, a query string, a database row…). Every read returns its error as a value.
class DataReader
{
public:
  virtual ~DataReader() noexcept = default;

  virtual std::string_view getMimeType() const noexcept = 0;

  virtual std::optional<std::string> hasField(std::string_view fieldName) const noexcept    = 0;
  virtual std::optional<std::string> isNullField(std::string_view fieldName) const noexcept = 0;

  virtual std::optional<std::string> getInt8Field(std::string_view fieldName, std::optional<int8_t>& value) const noexcept   = 0;
  virtual std::optional<std::string> getInt16Field(std::string_view fieldName, std::optional<int16_t>& value) const noexcept = 0;
  virtual std::optional<std::string> getInt32Field(std::string_view fieldName, std::optional<int32_t>& value) const noexcept = 0;
  virtual std::optional<std::string> getInt64Field(std::string_view fieldName, std::optional<int64_t>& value) const noexcept = 0;

  virtual std::optional<std::string> getUInt8Field(std::string_view fieldName, std::optional<uint8_t>& value) const noexcept   = 0;
  virtual std::optional<std::string> getUInt16Field(std::string_view fieldName, std::optional<uint16_t>& value) const noexcept = 0;
  virtual std::optional<std::string> getUInt32Field(std::string_view fieldName, std::optional<uint32_t>& value) const noexcept = 0;
  virtual std::optional<std::string> getUInt64Field(std::string_view fieldName, std::optional<uint64_t>& value) const noexcept = 0;

  virtual std::optional<std::string> isStringField(std::string_view fieldName) const noexcept                                     = 0;
  virtual std::optional<std::string> getStringField(std::string_view fieldName, std::optional<std::string>& value) const noexcept = 0;

  virtual std::optional<std::string> isBoolField(std::string_view fieldName) const noexcept                              = 0;
  virtual std::optional<std::string> getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept = 0;

  virtual std::optional<std::string> getF32Field(std::string_view fieldName, std::optional<float>& value) const noexcept  = 0;
  virtual std::optional<std::string> getF64Field(std::string_view fieldName, std::optional<double>& value) const noexcept = 0;

  virtual std::optional<std::string> isArrayField(std::string_view fieldName) const noexcept                               = 0;
  virtual std::optional<std::string> getArrayFieldSize(std::string_view fieldName, std::uint64_t& size) const noexcept     = 0;
  virtual std::unique_ptr<DataReader> getArrayFieldElement(std::string_view fieldName, std::uint64_t index) const noexcept = 0;
  virtual std::optional<std::string> isNestedObjectField(std::string_view fieldName) const noexcept                        = 0;
  virtual std::unique_ptr<DataReader> getNestedObjectField(std::string_view fieldName) const noexcept                      = 0;

  virtual std::optional<std::string> getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept = 0;

  /// A key of the object read that is none of `known`, or std::nullopt: what a strict model (boxpp's
  /// settings, a service's settings model) refuses instead of ignoring. Called after the model's fields
  /// were read. A reader that can't list its keys (a query string, a database row) finds none.
  virtual std::optional<std::string> unknownField(const std::vector<std::string_view>& known) const noexcept;
};

} // namespace boxpp
