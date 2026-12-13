#include <boxpp/model/NoCodecRegistered.hpp>

namespace boxpp
{

std::string noCodecRegistered(const std::string_view what, const std::string_view mimeType) noexcept
{
  std::string message = "No ";
  message.append(what).append(" registered for MIME type: ").append(mimeType);
  return message;
}

} // namespace boxpp
