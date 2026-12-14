#pragma once

#include <functional>
#include <string>

#include <boxpp/service/telegram/TgMessage.hpp>

namespace boxpp
{

class BaseService;

/// One message a bot takes (`tgbot/<bot>/<Model>`, a command, or `tgbot/<bot>/text`, plain text, in
/// the service spec), as BOXPP_TG_MESSAGE registers it (TgRouteMacros.hpp) and bindTgRoutes
/// (TgRouteBinding.hpp) gives it to its bot.
struct TgRoute
{
  std::string bot;         ///< the resources.tgbot name
  std::string command;     ///< without '/'; empty for the plain-text handler
  std::string description; ///< the command's text in the bot's menu
  std::string usage;       ///< "/echo <text…>", the reply to arguments that don't validate
  bool restOfLine = false; ///< the model's last field, a string, takes the rest of the line
  std::string label;       ///< "bot/Model", for the logs
  /// Runs the handler on a message (boxpp::callTgHandler, boxpp::runTgHandler); gets its own route.
  std::function<void(BaseService& service, const TgRoute& route, const TgMessage& message)> handler;
};

} // namespace boxpp
