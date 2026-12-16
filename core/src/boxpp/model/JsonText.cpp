#include <boxpp/model/JsonText.hpp>

// Written with the JSON adapter the build compiles (BOXPP_USE_RAPIDJSON_ADAPTER), like
// everything else in core: the text a generated validator hands to setRawJsonField, and every
// model's toJson().
#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
#include <boxpp/adapters/json/RapidJsonWriter.hpp>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#else
#include <boxpp/adapters/json/NlohmannJsonWriter.hpp>
#include <nlohmann/json.hpp>
#endif

namespace boxpp
{

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER

WriteResult<std::string> writeJsonText(const std::function<WriteResult<>(DataWriter&)>& write) noexcept
{
  rapidjson::Document document;
  RapidJsonWriter writer(document);
  const WriteResult<> written = write(writer);
  if (written.error)
  {
    return {written.error, std::nullopt, std::nullopt};
  }

  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer> textWriter(buffer);
  document.Accept(textWriter);
  return {std::nullopt, written.id, std::string(buffer.GetString(), buffer.GetSize())};
}

#else

WriteResult<std::string> writeJsonText(const std::function<WriteResult<>(DataWriter&)>& write) noexcept
{
  nlohmann::json json;
  NlohmannJsonWriter writer(json);
  const WriteResult<> written = write(writer);
  if (written.error)
  {
    return {written.error, std::nullopt, std::nullopt};
  }

  return {std::nullopt, written.id, json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)};
}

#endif

} // namespace boxpp
