#pragma once

#include <vector>

#include <boxpp/service/telegram/TgRoute.hpp>

namespace boxpp
{

class BaseService;

/// Gives every bot its commands (with their menu text) and its plain-text handler; the generated
/// setupTgBotRoutes() calls it with the routes of its service. A message is logged before its
/// handler runs when the bot's `log_commands` (a command) or `log_messages` (plain text) is set.
void bindTgRoutes(BaseService& service, const std::vector<TgRoute>& routes) noexcept;

} // namespace boxpp
