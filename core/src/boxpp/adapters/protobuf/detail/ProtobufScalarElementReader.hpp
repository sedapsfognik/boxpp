#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <variant>

#include <boxpp/adapters/IDataReader.hpp>

#include <string_view>

namespace boxpp::detail
{

/// One scalar element of a repeated protobuf field, read as a model with one field, "value":
/// how ArrayFieldValidator checks each element of an array of scalars.
class ProtobufScalarElementReader : public IDataReader
{
public:
  using ScalarValue = std::variant<std::monostate, bool, int32_t, int64_t, uint32_t, uint64_t, float, double, std::string>;

  explicit ProtobufScalarElementReader(ScalarValue value) noexcept;

  std::string_view getMimeType() const noexcept override;

  std::optional<std::string> hasField(std::string_view fieldName) const noexcept override;

  std::optional<std::string> isNullField(std::string_view) const noexcept override;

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

  std::optional<std::string> isArrayField(std::string_view) const noexcept override;

  std::optional<std::string> getArrayFieldSize(std::string_view, std::uint64_t&) const noexcept override;

  std::unique_ptr<IDataReader> getArrayFieldElement(std::string_view, std::uint64_t) const noexcept override;

  std::optional<std::string> isNestedObjectField(std::string_view) const noexcept override;

  std::unique_ptr<IDataReader> getNestedObjectField(std::string_view) const noexcept override;

  std::optional<std::string> getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override;

private:
  template<typename T>
  std::optional<std::string> getIntegerField(std::string_view fieldName, std::optional<T>& value) const noexcept;

  ScalarValue value_;
};

} // namespace boxpp::detail
