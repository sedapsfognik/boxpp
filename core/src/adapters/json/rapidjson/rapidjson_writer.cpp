#include <boxpp/adapters/adapter_registry.hpp>
#include <boxpp/adapters/json/rapidjson/rapidjson_writer.hpp>

namespace boxpp
{

namespace
{
#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
// Auto-register RapidJSON writer for application/json MIME type
struct RapidJsonWriterRegistrar
{
  RapidJsonWriterRegistrar()
  {
    AdapterRegistry::instance().registerJsonWriter<rapidjson::Document>("application/json",
                                                                        [](rapidjson::Document& doc)
                                                                        {
                                                                          return std::make_unique<RapidJsonWriter>(doc);
                                                                        });
  }
};
static RapidJsonWriterRegistrar rapidJsonWriterRegistrar;
#endif
} // namespace

RapidJsonWriter::RapidJsonWriter(rapidjson::Document& doc) noexcept : doc_(doc)
{
  doc_.SetObject();
}

std::string_view RapidJsonWriter::getMimeType() const
{
  return "application/json";
}

std::optional<int64_t> RapidJsonWriter::commit()
{
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setInt8Field(std::string_view fieldName, int8_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value val(static_cast<int>(value));
  doc_.AddMember(key, val, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setInt16Field(std::string_view fieldName, int16_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value val(static_cast<int>(value));
  doc_.AddMember(key, val, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setInt32Field(std::string_view fieldName, int32_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value val(value);
  doc_.AddMember(key, val, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setInt64Field(std::string_view fieldName, int64_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value val(value);
  doc_.AddMember(key, val, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setUInt8Field(std::string_view fieldName, uint8_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value val(static_cast<unsigned int>(value));
  doc_.AddMember(key, val, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setUInt16Field(std::string_view fieldName, uint16_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value val(static_cast<unsigned int>(value));
  doc_.AddMember(key, val, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setUInt32Field(std::string_view fieldName, uint32_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value val(value);
  doc_.AddMember(key, val, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setUInt64Field(std::string_view fieldName, uint64_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value val(value);
  doc_.AddMember(key, val, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setStringField(std::string_view fieldName, const std::string& value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value val(value.data(), static_cast<rapidjson::SizeType>(value.size()), doc_.GetAllocator());
  doc_.AddMember(key, val, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setBoolField(std::string_view fieldName, bool value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value val(value);
  doc_.AddMember(key, val, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setF32Field(std::string_view fieldName, float value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value val(value);
  doc_.AddMember(key, val, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setF64Field(std::string_view fieldName, double value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value val(value);
  doc_.AddMember(key, val, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setRawJsonField(std::string_view /*fieldName*/, const std::string& /*jsonStr*/)
{
  return std::string{ "setRawJsonField not supported by this writer" };
}

} // namespace boxpp
