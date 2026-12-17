#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <boxpp/adapters/AdapterRegistry.hpp>
#include <boxpp/adapters/json/NlohmannJsonWriter.hpp>
#include <boxpp/adapters/json/NlohmannJsonWriterRegistration.hpp>
#include <boxpp/service/detail/JsonWriting.hpp>
#include <nlohmann/json.hpp>

#include <string_view>

namespace boxpp::detail
{

namespace
{

/// Writes into `json` what `write` writes through the JSON writer for mimeType; the error, if any.
std::optional<std::string> writeJsonValue(std::string_view mimeType, const std::function<WriteResult<>(DataWriter&)>& write, nlohmann::json& json) noexcept
{
  ensureNlohmannJsonWriterRegistered();
  const std::unique_ptr<DataWriter> writer = AdapterRegistry::instance().createWriter(mimeType, json);
  if (!writer)
  {
    return "No writer registered for MIME type: " + std::string(mimeType);
  }

  return write(*writer).error;
}

WriteResult<std::string> failed(const std::string& error) noexcept
{
  return WriteResult<std::string>{"Serialization error: " + error, std::nullopt, std::nullopt};
}

} // namespace

WriteResult<std::string> writeJson(std::string_view mimeType, const std::function<WriteResult<>(DataWriter&)>& write) noexcept
{
  nlohmann::json json;
  const std::optional<std::string> error = writeJsonValue(mimeType, write, json);
  if (error)
  {
    return failed(*error);
  }

  return WriteResult<std::string>{std::nullopt, std::nullopt, json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)};
}

WriteResult<std::string>
writeJsonList(std::string_view mimeType, const std::uint64_t count, const std::function<WriteResult<>(std::uint64_t, DataWriter&)>& write) noexcept
{
  nlohmann::json list = nlohmann::json::array();
  for (std::uint64_t i = 0; i < count; ++i)
  {
    nlohmann::json element;

    const std::optional<std::string> error = writeJsonValue(
      mimeType,
      [&write, i](DataWriter& writer)
      {
        return write(i, writer);
      },
      element);

    if (error)
    {
      return failed("[" + std::to_string(i) + "] " + *error);
    }

    list.push_back(std::move(element));
  }

  return WriteResult<std::string>{std::nullopt, std::nullopt, list.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)};
}

} // namespace boxpp::detail
