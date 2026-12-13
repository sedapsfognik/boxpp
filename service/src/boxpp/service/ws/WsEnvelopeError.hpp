#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace boxpp
{

/// Why a WebSocket text is not a valid envelope (WsEnvelope.hpp), with what could be read of it.
struct WsEnvelopeError
{
  std::optional<std::uint32_t> typeId;
  std::optional<std::uint64_t> id;
  std::string message;
};

} // namespace boxpp
