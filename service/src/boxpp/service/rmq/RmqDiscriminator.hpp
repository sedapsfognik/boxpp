#pragma once

#include <optional>
#include <string>

namespace boxpp
{

/// The value of a body's family field, as JSON text, or why there is none (rmqDiscriminator,
/// RmqDispatch.hpp).
struct RmqDiscriminator
{
  std::optional<std::string> value; ///< "2" / "\"note_stored\""
  std::string error;
};

} // namespace boxpp
