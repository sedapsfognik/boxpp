#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <variant>

#include <boxpp/service/ws/WsEnvelope.hpp>
#include <nlohmann/json.hpp>

namespace boxpp
{

std::variant<WsMessage, WsEnvelopeError> parseWsEnvelope(const std::string& text) noexcept
{
  const nlohmann::json envelope = nlohmann::json::parse(text, nullptr, /*allow_exceptions=*/false);
  if (envelope.is_discarded() || !envelope.is_object())
  {
    return WsEnvelopeError{std::nullopt, std::nullopt, "a message must be a JSON object {\"type_id\": …, \"data\": {…}}"};
  }

  const auto idField = envelope.find("id");
  if (idField != envelope.end() && !idField->is_number_unsigned())
  {
    return WsEnvelopeError{std::nullopt, std::nullopt, "'id' must be a non-negative integer"};
  }

  const std::optional<std::uint64_t> id = idField != envelope.end() ? std::optional<std::uint64_t>(idField->get<std::uint64_t>()) : std::nullopt;

  const auto typeIdField = envelope.find("type_id");
  if (typeIdField == envelope.end())
  {
    return WsEnvelopeError{std::nullopt, id, "'type_id' is missing"};
  }

  if (!typeIdField->is_number_unsigned() || typeIdField->get<std::uint64_t>() == 0 ||
      typeIdField->get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max())
  {
    return WsEnvelopeError{std::nullopt, id, "'type_id' must be a positive integer"};
  }

  const std::uint32_t typeId = static_cast<std::uint32_t>(typeIdField->get<std::uint64_t>());

  const auto data   = envelope.find("data");
  const bool noData = data == envelope.end() || data->is_null();
  if (!noData && !data->is_object())
  {
    return WsEnvelopeError{typeId, id, "'data' must be a JSON object"};
  }

  return WsMessage{
    .typeId = typeId,
    .id     = id,
    .data   = noData ? std::string("{}") : data->dump(),
  };
}

std::string wsReply(const WsMessage& to, const std::string& dataJson) noexcept
{
  std::string reply = "{\"type_id\":" + std::to_string(to.typeId);
  if (to.id)
  {
    reply += ",\"id\":" + std::to_string(*to.id);
  }

  reply += ",\"data\":" + dataJson + "}";
  return reply;
}

std::string
wsError(const std::optional<std::uint32_t> typeId, const std::optional<std::uint64_t> id, const std::int32_t code, const std::string& message) noexcept
{
  nlohmann::json reply = nlohmann::json::object();
  if (typeId)
  {
    reply.emplace("type_id", *typeId);
  }

  if (id)
  {
    reply.emplace("id", *id);
  }

  reply.emplace("error", nlohmann::json{{"code", code}, {"message", message}});
  return reply.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace boxpp
