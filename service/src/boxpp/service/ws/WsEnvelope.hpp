#pragma once

// The envelope of every WebSocket message boxpp exchanges.
//
// A client connects to a WebSocket server (ws://host:port/<server name>) and
// sends JSON messages; type_id (a positive integer: the `const:` the message
// model gives its family's `unique: override` field) selects the handler, data
// is the message model, id is optional (a non-negative integer the client picks)
// and comes back unchanged in the reply:
//
//   → {"type_id": 2, "id": 17, "data": {"public_id": "550e8400-…"}}
//   ← {"type_id": 2, "id": 17, "data": {"id": 1, "text": "…", …}}
//   ← {"type_id": 2, "id": 17, "error": {"code": 404, "message": "…"}}
//
// A message that is not a valid envelope gets an error reply too, with
// whatever of type_id and id could be read.

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <variant>

#include <nlohmann/json.hpp>

namespace boxpp
{

/// One received message: its type, the client's correlation id (a non-negative
/// integer, echoed back as is) and the data as JSON text.
struct WsMessage
{
  uint32_t typeId = 0;
  std::optional<uint64_t> id;
  std::string data; ///< the "data" object as JSON text ("{}" when absent)
};

/// Why a text is not a valid envelope, with what could be read of it.
struct WsEnvelopeError
{
  std::optional<uint32_t> typeId;
  std::optional<uint64_t> id;
  std::string message;
};

inline std::variant<WsMessage, WsEnvelopeError> parseWsEnvelope(const std::string& text) noexcept
{
  const auto json = nlohmann::json::parse(text, nullptr, /*allow_exceptions=*/false);
  if (json.is_discarded() || !json.is_object())
  {
    return WsEnvelopeError{std::nullopt, std::nullopt, "a message must be a JSON object {\"type_id\": …, \"data\": {…}}"};
  }

  const auto idField = json.find("id");
  if (idField != json.end() && !idField->is_number_unsigned())
  {
    return WsEnvelopeError{std::nullopt, std::nullopt, "'id' must be a non-negative integer"};
  }
  const std::optional<uint64_t> id = idField != json.end() ? std::optional<uint64_t>(idField->get<uint64_t>()) : std::nullopt;

  const auto typeIdField = json.find("type_id");
  if (typeIdField == json.end())
  {
    return WsEnvelopeError{std::nullopt, id, "'type_id' is missing"};
  }
  if (!typeIdField->is_number_unsigned() || typeIdField->get<uint64_t>() == 0 || typeIdField->get<uint64_t>() > std::numeric_limits<uint32_t>::max())
  {
    return WsEnvelopeError{std::nullopt, id, "'type_id' must be a positive integer"};
  }
  const auto typeId = static_cast<uint32_t>(typeIdField->get<uint64_t>());

  const auto data   = json.find("data");
  const bool noData = data == json.end() || data->is_null();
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

/// The reply to a message: its type_id and id, and the data (JSON text of the reply model).
inline std::string wsReply(const WsMessage& to, const std::string& dataJson) noexcept
{
  std::string out = "{\"type_id\":" + std::to_string(to.typeId);
  if (to.id)
  {
    out += ",\"id\":" + std::to_string(*to.id);
  }
  out += ",\"data\":" + dataJson + "}";
  return out;
}

/// An error reply; type_id and id are included when they are known.
inline std::string wsError(std::optional<uint32_t> typeId, std::optional<uint64_t> id, std::int32_t code, const std::string& message) noexcept
{
  nlohmann::json out = nlohmann::json::object();
  if (typeId)
  {
    out.emplace("type_id", *typeId);
  }
  if (id)
  {
    out.emplace("id", *id);
  }
  out.emplace("error", nlohmann::json{{"code", code}, {"message", message}});
  return out.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace boxpp
