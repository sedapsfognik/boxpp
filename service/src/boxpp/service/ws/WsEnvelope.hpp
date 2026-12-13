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
#include <optional>
#include <string>
#include <variant>

#include <boxpp/service/ws/WsEnvelopeError.hpp>
#include <boxpp/service/ws/WsMessage.hpp>

namespace boxpp
{

/// The message a received text holds, or why it holds none.
std::variant<WsMessage, WsEnvelopeError> parseWsEnvelope(const std::string& text) noexcept;

/// The reply to a message: its type_id and id, and the data (JSON text of the reply model).
std::string wsReply(const WsMessage& to, const std::string& dataJson) noexcept;

/// An error reply; type_id and id are included when they are known.
std::string wsError(std::optional<std::uint32_t> typeId, std::optional<std::uint64_t> id, std::int32_t code, const std::string& message) noexcept;

} // namespace boxpp
