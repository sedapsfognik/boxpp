#pragma once

#include <string>
#include <utility>
#include <vector>

namespace boxpp
{

/// A bot's commands: (command without '/', description), as in its menu (TgBotClient::menu()).
using TgMenu = std::vector<std::pair<std::string, std::string>>;

} // namespace boxpp
