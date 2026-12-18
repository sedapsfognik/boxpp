#include <vector>

#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/LogPreview.hpp>
#include <boxpp/service/telegram/TgBotClient.hpp>
#include <boxpp/service/telegram/TgRouteBinding.hpp>
#include <settings/TgBotSettings.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

namespace
{

/// Whether the bot logs the messages of this route: its `log_commands` for a command, its
/// `log_messages` for plain text.
bool logsMessagesOf(const BaseService& service, const TgRoute& route) noexcept
{
  const TgBotSettings::CPtr tgBotSettings = service.getTgBotSettings(route.bot);
  if (!tgBotSettings)
  {
    return false;
  }

  return route.command.empty() ? tgBotSettings->logMessages().value_or(false) : tgBotSettings->logCommands().value_or(false);
}

} // namespace

void bindTgRoutes(BaseService& service, const std::vector<TgRoute>& routes) noexcept
{
  for (const TgRoute& route : routes)
  {
    const bool logMessages = logsMessagesOf(service, route);

    TgBotClient::CommandCallback runRoute = [&service, route, logMessages](const TgMessage& message)
    {
      if (logMessages)
      {
        spdlog::info("[tgbot] {} from={} text={}", route.label, message.fromUser, bodyPreview(message.text));
      }

      route.handler(service, route, message);
    };

    if (route.command.empty())
    {
      service.getTgBot(route.bot).onText(std::move(runRoute));
    }
    else
    {
      service.getTgBot(route.bot).onCommand(route.command, route.description, std::move(runRoute));
    }
  }
}

} // namespace boxpp
