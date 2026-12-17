#include <boxpp/adapters/AdapterRegistry.hpp>
#include <boxpp/adapters/json/NlohmannJsonWriter.hpp>
#include <nlohmann/json.hpp>

namespace boxpp
{

namespace
{

// Sets `fieldName` of the object being written. Only an object (or null, which becomes one)
// has fields: nlohmann throws for anything else, so that is an error here.
std::optional<std::string> putField(nlohmann::json& target, const std::string_view fieldName, nlohmann::json value) noexcept
{
  if (!target.is_object() && !target.is_null())
  {
    return "Field '" + std::string(fieldName) + "' can't be written into a JSON " + target.type_name();
  }

  target[std::string(fieldName)] = std::move(value); // safe: an object or null, checked above
  return std::nullopt;
}

} // namespace

namespace
{
#ifdef BOXPP_USE_NLOHMANNJSON_ADAPTER
// Registers the nlohmann JSON writer for application/json MIME type during static initialisation.
bool registerNlohmannWriter() noexcept
{
  AdapterRegistry::instance().registerJsonWriter<nlohmann::json>("application/json",
                                                                 [](nlohmann::json& json)
                                                                 {
                                                                   return std::make_unique<NlohmannJsonWriter>(json);
                                                                 });

  return true;
}

[[maybe_unused]] const bool nlohmannWriterRegistered = registerNlohmannWriter();
#endif
} // namespace

NlohmannJsonWriter::NlohmannJsonWriter(nlohmann::json& json) noexcept : json_(json)
{
}

std::string_view NlohmannJsonWriter::getMimeType() const noexcept
{
  return "application/json";
}

CommitResult NlohmannJsonWriter::commit() noexcept
{
  return {};
}

std::optional<std::string> NlohmannJsonWriter::setInt8Field(const std::string_view fieldName, const int8_t value) noexcept
{
  return putField(json_, fieldName, value);
}

std::optional<std::string> NlohmannJsonWriter::setInt16Field(const std::string_view fieldName, const int16_t value) noexcept
{
  return putField(json_, fieldName, value);
}

std::optional<std::string> NlohmannJsonWriter::setInt32Field(const std::string_view fieldName, const int32_t value) noexcept
{
  return putField(json_, fieldName, value);
}

std::optional<std::string> NlohmannJsonWriter::setInt64Field(const std::string_view fieldName, const int64_t value) noexcept
{
  return putField(json_, fieldName, value);
}

std::optional<std::string> NlohmannJsonWriter::setUInt8Field(const std::string_view fieldName, const uint8_t value) noexcept
{
  return putField(json_, fieldName, value);
}

std::optional<std::string> NlohmannJsonWriter::setUInt16Field(const std::string_view fieldName, const uint16_t value) noexcept
{
  return putField(json_, fieldName, value);
}

std::optional<std::string> NlohmannJsonWriter::setUInt32Field(const std::string_view fieldName, const uint32_t value) noexcept
{
  return putField(json_, fieldName, value);
}

std::optional<std::string> NlohmannJsonWriter::setUInt64Field(const std::string_view fieldName, const uint64_t value) noexcept
{
  return putField(json_, fieldName, value);
}

std::optional<std::string> NlohmannJsonWriter::setStringField(const std::string_view fieldName, const std::string& value) noexcept
{
  return putField(json_, fieldName, value);
}

std::optional<std::string> NlohmannJsonWriter::setBoolField(const std::string_view fieldName, const bool value) noexcept
{
  return putField(json_, fieldName, value);
}

std::optional<std::string> NlohmannJsonWriter::setF32Field(const std::string_view fieldName, const float value) noexcept
{
  return putField(json_, fieldName, value);
}

std::optional<std::string> NlohmannJsonWriter::setF64Field(const std::string_view fieldName, const double value) noexcept
{
  return putField(json_, fieldName, value);
}

std::optional<std::string> NlohmannJsonWriter::setRawJsonField(const std::string_view fieldName, const std::string& jsonStr) noexcept
{
  nlohmann::json parsed = nlohmann::json::parse(jsonStr, nullptr, /*allow_exceptions=*/false);
  if (parsed.is_discarded())
  {
    return std::string{"setRawJsonField: '"} + std::string{fieldName} + "' is not JSON";
  }

  return putField(json_, fieldName, std::move(parsed));
}

} // namespace boxpp
