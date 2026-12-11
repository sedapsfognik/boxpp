#pragma once

#include <string>

#include <boxpp/adapters/data_reader.hpp>
#include <google/protobuf/message.h>

namespace boxpp
{

// Usage:
//   MyProtoMessage msg;
//   msg.set_name("John");
//   ProtobufMessageReader reader(msg);
//   std::optional<std::string> name;
//   reader.getStringField("name", name);  // name == "John"
class ProtobufMessageReader : public IDataReader
{
public:
  explicit ProtobufMessageReader(const google::protobuf::Message& message) noexcept;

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

private:
  const google::protobuf::Message& message_;
  const google::protobuf::Descriptor* descriptor_;
  const google::protobuf::Reflection* reflection_;

  struct ResolvedField
  {
    const google::protobuf::Message* message;
    const google::protobuf::Descriptor* descriptor;
    const google::protobuf::Reflection* reflection;
    const google::protobuf::FieldDescriptor* field;
  };

  ResolvedField resolveField(std::string_view fieldPath) const noexcept;
};

} // namespace boxpp
