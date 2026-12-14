// boxpp/service/telegram/TgTextParsing.hpp — how a Telegram bot reads a chat message (command,
// the bot it names, arguments).

#include <string>

#include <boxpp/service/telegram/TgText.hpp>
#include <boxpp/service/telegram/TgTextParsing.hpp>
#include <gtest/gtest.h>

using boxpp::parseTgText;

TEST(TgTextParsingTest, CommandAndArguments)
{
  const auto t = parseTgText("/refund 12 broken  box");
  EXPECT_EQ(t.command, "refund");
  EXPECT_EQ(t.args, "12 broken  box");
  EXPECT_EQ(t.addressee, "");
}

TEST(TgTextParsingTest, CommandAloneAndSpacing)
{
  EXPECT_EQ(parseTgText("/start").command, "start");
  EXPECT_EQ(parseTgText("/start").args, "");
  EXPECT_EQ(parseTgText("/say\n  hi \t").args, "hi");
}

TEST(TgTextParsingTest, CommandsAreCaseInsensitive)
{
  EXPECT_EQ(parseTgText("/Notes 5").command, "notes");
}

TEST(TgTextParsingTest, TheBotACommandNames)
{
  const auto t = parseTgText("/start@DemoBot payload");
  EXPECT_EQ(t.command, "start");
  EXPECT_EQ(t.addressee, "DemoBot");
  EXPECT_EQ(t.args, "payload");
  EXPECT_FALSE(boxpp::tgForAnotherBot(t, "demobot")); // usernames are case-insensitive
  EXPECT_TRUE(boxpp::tgForAnotherBot(t, "OtherBot"));
  EXPECT_FALSE(boxpp::tgForAnotherBot(parseTgText("/start"), "OtherBot")); // no @bot: for every bot
}

TEST(TgTextParsingTest, PlainText)
{
  const auto t = parseTgText("  hello there ");
  EXPECT_EQ(t.command, "");
  EXPECT_EQ(t.args, "hello there");
  EXPECT_EQ(parseTgText("/").command, "");       // a lone slash is text
  EXPECT_EQ(parseTgText("/@bot x").command, ""); // so is a slash with no command
  EXPECT_EQ(parseTgText("").command, "");
}
