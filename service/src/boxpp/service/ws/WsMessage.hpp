#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace boxpp
{

/// One received WebSocket message (WsEnvelope.hpp): its type, the client's correlation id (a
/// non-negative integer, echoed back as is) and the data as JSON text.
struct WsMessage
{
  std::uint32_t typeId = 0;
  std::optional<std::uint64_t> id;
  std::string data; ///< the "data" object as JSON text ("{}" when absent)
};

} // namespace boxpp
