#include <string>

#include <boxpp/service/telegram/TgReplies.hpp>

#include <string_view>

namespace boxpp
{

namespace
{

constexpr std::string_view warningSign = "\xE2\x9A\xA0\xEF\xB8\x8F"; // ⚠️

} // namespace

std::string tgMenuText(const TgMenu& menu) noexcept
{
  std::string text;
  for (const auto& [command, description] : menu)
  {
    text += "\n/" + command + " — " + description;
  }

  return text;
}

std::string tgUnknownCommandReply(const std::string_view command, const TgMenu& menu) noexcept
{
  return "Unknown command /" + std::string(command) + "." + (menu.empty() ? "" : " Commands:" + tgMenuText(menu));
}

std::string tgNotACommandReply(const TgMenu& menu) noexcept
{
  return menu.empty() ? std::string("This bot takes no messages.") : "Send a command:" + tgMenuText(menu);
}

std::string tgInternalErrorReply() noexcept
{
  return std::string(warningSign) + " Something went wrong. Please try again later.";
}

std::string tgInvalidArgsReply(const std::string_view error, const std::string_view usage) noexcept
{
  return std::string(warningSign) + " " + std::string(error) + (usage.empty() ? std::string() : "\nUsage: " + std::string(usage));
}

} // namespace boxpp
