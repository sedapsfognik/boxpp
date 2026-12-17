#include <cstdint>

#include <boxpp/adapters/AdapterRegistry.hpp>
#include <boxpp/adapters/json/RapidJsonWriter.hpp>

namespace boxpp
{

namespace
{
#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
// Registers the RapidJSON writer for application/json MIME type during static initialisation.
bool registerRapidJsonWriter() noexcept
{
  AdapterRegistry::instance().registerJsonWriter<rapidjson::Document>("application/json",
                                                                      [](rapidjson::Document& doc)
                                                                      {
                                                                        return std::make_unique<RapidJsonWriter>(doc);
                                                                      });

  return true;
}

[[maybe_unused]] const bool rapidJsonWriterRegistered = registerRapidJsonWriter();
#endif
} // namespace

RapidJsonWriter::RapidJsonWriter(rapidjson::Document& doc) noexcept : doc_(doc)
{
  doc_.SetObject();
}

std::string_view RapidJsonWriter::getMimeType() const noexcept
{
  return "application/json";
}

CommitResult RapidJsonWriter::commit() noexcept
{
  return {};
}

std::optional<std::string> RapidJsonWriter::setInt8Field(const std::string_view fieldName, const int8_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value member(static_cast<std::int32_t>(value));
  doc_.AddMember(key, member, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setInt16Field(const std::string_view fieldName, const int16_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value member(static_cast<std::int32_t>(value));
  doc_.AddMember(key, member, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setInt32Field(const std::string_view fieldName, const int32_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value member(value);
  doc_.AddMember(key, member, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setInt64Field(const std::string_view fieldName, const int64_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value member(value);
  doc_.AddMember(key, member, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setUInt8Field(const std::string_view fieldName, const uint8_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value member(static_cast<std::uint32_t>(value));
  doc_.AddMember(key, member, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setUInt16Field(const std::string_view fieldName, const uint16_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value member(static_cast<std::uint32_t>(value));
  doc_.AddMember(key, member, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setUInt32Field(const std::string_view fieldName, const uint32_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value member(value);
  doc_.AddMember(key, member, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setUInt64Field(const std::string_view fieldName, const uint64_t value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value member(value);
  doc_.AddMember(key, member, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setStringField(const std::string_view fieldName, const std::string& value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value member(value.data(), static_cast<rapidjson::SizeType>(value.size()), doc_.GetAllocator());
  doc_.AddMember(key, member, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setBoolField(const std::string_view fieldName, const bool value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value member(value);
  doc_.AddMember(key, member, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setF32Field(const std::string_view fieldName, const float value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value member(value);
  doc_.AddMember(key, member, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setF64Field(const std::string_view fieldName, const double value) noexcept
{
  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value member(value);
  doc_.AddMember(key, member, doc_.GetAllocator());
  return std::nullopt;
}

std::optional<std::string> RapidJsonWriter::setRawJsonField(const std::string_view fieldName, const std::string& jsonStr) noexcept
{
  rapidjson::Document parsed;
  parsed.Parse(jsonStr.c_str(), jsonStr.size());
  if (parsed.HasParseError())
  {
    return std::string{"setRawJsonField: '"} + std::string{fieldName} + "' is not JSON";
  }

  rapidjson::Value key(fieldName.data(), static_cast<rapidjson::SizeType>(fieldName.size()), doc_.GetAllocator());
  rapidjson::Value value;
  value.CopyFrom(parsed, doc_.GetAllocator());
  doc_.AddMember(key, value, doc_.GetAllocator());
  return std::nullopt;
}

} // namespace boxpp
