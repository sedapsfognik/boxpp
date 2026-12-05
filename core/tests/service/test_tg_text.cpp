// boxpp/service/TgText.hpp — how a Telegram bot reads a chat message (command,
// the bot it names, arguments) and what it answers when no handler runs.

#include <boxpp/service/TgText.hpp>

#include <gtest/gtest.h>

#include <string>

using boxpp::parseTgText;

TEST(TgTextTest, CommandAndArguments)
{
  const auto t = parseTgText("/refund 12 broken  box");
  EXPECT_EQ(t.command, "refund");
  EXPECT_EQ(t.args, "12 broken  box");
  EXPECT_EQ(t.addressee, "");
}

TEST(TgTextTest, CommandAloneAndSpacing)
{
  EXPECT_EQ(parseTgText("/start").command, "start");
  EXPECT_EQ(parseTgText("/start").args, "");
  EXPECT_EQ(parseTgText("/say\n  hi \t").args, "hi");
}

TEST(TgTextTest, CommandsAreCaseInsensitive)
{
  EXPECT_EQ(parseTgText("/Notes 5").command, "notes");
}

TEST(TgTextTest, TheBotACommandNames)
{
  const auto t = parseTgText("/start@DemoBot payload");
  EXPECT_EQ(t.command, "start");
  EXPECT_EQ(t.addressee, "DemoBot");
  EXPECT_EQ(t.args, "payload");
  EXPECT_FALSE(boxpp::tgForAnotherBot(t, "demobot")); // usernames are case-insensitive
  EXPECT_TRUE(boxpp::tgForAnotherBot(t, "OtherBot"));
  EXPECT_FALSE(boxpp::tgForAnotherBot(parseTgText("/start"), "OtherBot")); // no @bot: for every bot
}

TEST(TgTextTest, PlainText)
{
  const auto t = parseTgText("  hello there ");
  EXPECT_EQ(t.command, "");
  EXPECT_EQ(t.args, "hello there");
  EXPECT_EQ(parseTgText("/").command, "");      // a lone slash is text
  EXPECT_EQ(parseTgText("/@bot x").command, ""); // so is a slash with no command
  EXPECT_EQ(parseTgText("").command, "");
}

TEST(TgTextTest, Replies)
{
  const boxpp::TgMenu menu{ { "notes", "List the latest notes" }, { "start", "Greet" } };
  EXPECT_EQ(boxpp::tgMenuText(menu), "\n/notes — List the latest notes\n/start — Greet");
  EXPECT_EQ(boxpp::tgUnknownCommandReply("nope", menu),
            "Unknown command /nope. Commands:\n/notes — List the latest notes\n/start — Greet");
  EXPECT_EQ(boxpp::tgNotACommandReply(menu), "Send a command:\n/notes — List the latest notes\n/start — Greet");
  EXPECT_EQ(boxpp::tgNotACommandReply({}), "This bot takes no messages.");
  EXPECT_EQ(boxpp::tgInvalidArgsReply("[limit] too big", "/notes <limit>"),
            "\xE2\x9A\xA0\xEF\xB8\x8F [limit] too big\nUsage: /notes <limit>");
}
