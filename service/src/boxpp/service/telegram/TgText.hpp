#pragma once

#include <string>

namespace boxpp
{

/// A chat message split into its command, the bot it names and the rest (parseTgText,
/// TgTextParsing.hpp).
struct TgText
{
  std::string command;   ///< lower case, without '/' and "@bot"; empty for plain text
  std::string addressee; ///< the "@bot" of "/cmd@bot", without '@'; empty when not given
  std::string args;      ///< the text after the command, trimmed; the whole text for plain text
};

} // namespace boxpp
