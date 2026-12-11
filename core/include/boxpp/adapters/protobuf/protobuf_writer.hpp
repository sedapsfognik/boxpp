#pragma once

#include <string>

#include <boxpp/adapters/data_writer.hpp>
#include <google/protobuf/message.h>

namespace boxpp
{

// Usage:
//   MyProtoMessage msg;
//   ProtobufMessageWriter writer(msg);
//   writer.setStringField("name", "John");
//   writer.setInt32Field("age", 30);
class ProtobufMessageWriter : public IDataWriter
{
public:
  explicit ProtobufMessageWriter(google::protobuf::Message& message) noexcept;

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
  google::protobuf::Message& message_;
  const google::protobuf::Descriptor* descriptor_;
  const google::protobuf::Reflection* reflection_;

  struct ResolvedField
  {
    google::protobuf::Message* message;
    const google::protobuf::Descriptor* descriptor;
    const google::protobuf::Reflection* reflection;
    const google::protobuf::FieldDescriptor* field;
  };

  ResolvedField resolveField(std::string_view fieldPath) const noexcept;

  std::optional<std::string> setSignedIntegralField(std::string_view fieldName, int64_t value) noexcept;
  std::optional<std::string> setUnsignedIntegralField(std::string_view fieldName, uint64_t value) noexcept;
  std::optional<std::string> setFloatingField(std::string_view fieldName, double value) noexcept;
};

} // namespace boxpp
