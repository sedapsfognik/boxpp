#pragma once

// The envelope of every WebSocket message boxpp exchanges.
//
// A client connects to a WebSocket server (ws://host:port/<server name>) and
// sends JSON messages; type_id (a positive integer: the `const:` the message
// model gives its family's `unique: override` field) selects the handler, data
// is the message model, id is optional (a string or a number the client picks)
// and comes back unchanged in the reply:
//
//   → {"type_id": 2, "id": "17", "data": {"public_id": "550e8400-…"}}
//   ← {"type_id": 2, "id": "17", "data": {"id": 1, "text": "…", …}}
//   ← {"type_id": 2, "id": "17", "error": {"code": 404, "message": "…"}}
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

/// One received message: its type, the client's correlation id (any JSON
/// string or number, echoed back as is) and the data as JSON text.
struct WsMessage
{
  uint32_t typeId = 0;
  std::optional<nlohmann::json> id;
  std::string data; ///< the "data" object as JSON text ("{}" when absent)
};

/// Why a text is not a valid envelope, with what could be read of it.
struct WsEnvelopeError
{
  std::optional<uint32_t> typeId;
  std::optional<nlohmann::json> id;
  std::string message;
};

inline std::variant<WsMessage, WsEnvelopeError> parseWsEnvelope(const std::string& text)
{
  const auto json = nlohmann::json::parse(text, nullptr, /*allow_exceptions=*/false);
  if (json.is_discarded() || !json.is_object())
  {
    return WsEnvelopeError{ std::nullopt, std::nullopt, "a message must be a JSON object {\"type_id\": …, \"data\": {…}}" };
  }

  WsEnvelopeError error;
  const auto id = json.find("id");
  if (id != json.end())
  {
    if (!id->is_string() && !id->is_number())
    {
      error.message = "'id' must be a string or a number";
      return error;
    }
    error.id = *id;
  }

  const auto typeId = json.find("type_id");
  if (typeId == json.end())
  {
    error.message = "'type_id' is missing";
    return error;
  }
  if (!typeId->is_number_unsigned() || typeId->get<uint64_t>() == 0 ||
      typeId->get<uint64_t>() > std::numeric_limits<uint32_t>::max())
  {
    error.message = "'type_id' must be a positive integer";
    return error;
  }
  error.typeId = static_cast<uint32_t>(typeId->get<uint64_t>());

  WsMessage message;
  message.typeId = *error.typeId;
  message.id     = error.id;
  const auto data = json.find("data");
  if (data == json.end() || data->is_null())
  {
    message.data = "{}";
  }
  else if (!data->is_object())
  {
    error.message = "'data' must be a JSON object";
    return error;
  }
  else
  {
    message.data = data->dump();
  }
  return message;
}

/// The reply to a message: its type_id and id, and the data (JSON text of the reply model).
inline std::string wsReply(const WsMessage& to, const std::string& dataJson)
{
  std::string out = "{\"type_id\":" + std::to_string(to.typeId);
  if (to.id)
  {
    out += ",\"id\":" + to.id->dump();
  }
  out += ",\"data\":" + dataJson + "}";
  return out;
}

/// An error reply; type_id and id are included when they are known.
inline std::string wsError(std::optional<uint32_t> typeId,
                           const std::optional<nlohmann::json>& id,
                           int code,
                           const std::string& message)
{
  nlohmann::json out = nlohmann::json::object();
  if (typeId)
  {
    out["type_id"] = *typeId;
  }
  if (id)
  {
    out["id"] = *id;
  }
  out["error"] = { { "code", code }, { "message", message } };
  return out.dump();
}

} // namespace boxpp
