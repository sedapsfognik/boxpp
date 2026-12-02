#include <boxpp/adapters/adapter_registry.hpp>
#include <boxpp/adapters/json/nlohmann/nlohmann_writer.hpp>

namespace boxpp
{

namespace
{
#ifdef BOXPP_USE_NLOHMANNJSON_ADAPTER
// Auto-register nlohmann JSON writer for application/json MIME type
struct NlohmannWriterRegistrar
{
  NlohmannWriterRegistrar()
  {
    AdapterRegistry::instance().registerJsonWriter<nlohmann::json>("application/json",
                                                                   [](nlohmann::json& json)
                                                                   {
                                                                     return std::make_unique<NlohmannJsonWriter>(json);
                                                                   });
  }
};
static NlohmannWriterRegistrar nlohmannWriterRegistrar;
#endif
} // namespace

NlohmannJsonWriter::NlohmannJsonWriter(nlohmann::json& json) noexcept : json_(json)
{
}

std::string_view NlohmannJsonWriter::getMimeType() const
{
  return "application/json";
}

std::optional<int64_t> NlohmannJsonWriter::commit()
{
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonWriter::setInt8Field(std::string_view fieldName, int8_t value)
{
  json_[fieldName] = value;
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonWriter::setInt16Field(std::string_view fieldName, int16_t value)
{
  json_[fieldName] = value;
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonWriter::setInt32Field(std::string_view fieldName, int32_t value)
{
  json_[fieldName] = value;
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonWriter::setInt64Field(std::string_view fieldName, int64_t value)
{
  json_[fieldName] = value;
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonWriter::setUInt8Field(std::string_view fieldName, uint8_t value)
{
  json_[fieldName] = value;
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonWriter::setUInt16Field(std::string_view fieldName, uint16_t value)
{
  json_[fieldName] = value;
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonWriter::setUInt32Field(std::string_view fieldName, uint32_t value)
{
  json_[fieldName] = value;
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonWriter::setUInt64Field(std::string_view fieldName, uint64_t value)
{
  json_[fieldName] = value;
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonWriter::setStringField(std::string_view fieldName, const std::string& value)
{
  json_[fieldName] = value;
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonWriter::setBoolField(std::string_view fieldName, bool value)
{
  json_[fieldName] = value;
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonWriter::setF32Field(std::string_view fieldName, float value)
{
  json_[fieldName] = value;
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonWriter::setF64Field(std::string_view fieldName, double value)
{
  json_[fieldName] = value;
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonWriter::setRawJsonField(std::string_view fieldName, const std::string& jsonStr)
{
  try
  {
    json_[fieldName] = nlohmann::json::parse(jsonStr);
    return std::nullopt;
  }
  catch (const nlohmann::json::parse_error& e)
  {
    return std::string{ "setRawJsonField parse error for '" } + std::string{ fieldName } + "': " + e.what();
  }
}

} // namespace boxpp
