// boxpp/service/telegram/TgReplies.hpp — what a Telegram bot answers when no handler runs.

#include <string>

#include <boxpp/service/telegram/TgBotClient.hpp>
#include <boxpp/service/telegram/TgReplies.hpp>
#include <gtest/gtest.h>

TEST(TgRepliesTest, Replies)
{
  const boxpp::TgMenu menu{{"notes", "List the latest notes"}, {"start", "Greet"}};
  EXPECT_EQ(boxpp::tgMenuText(menu), "\n/notes — List the latest notes\n/start — Greet");
  EXPECT_EQ(boxpp::tgUnknownCommandReply("nope", menu), "Unknown command /nope. Commands:\n/notes — List the latest notes\n/start — Greet");
  EXPECT_EQ(boxpp::tgNotACommandReply(menu), "Send a command:\n/notes — List the latest notes\n/start — Greet");
  EXPECT_EQ(boxpp::tgNotACommandReply({}), "This bot takes no messages.");
  EXPECT_EQ(boxpp::tgInvalidArgsReply("[limit] too big", "/notes <limit>"), "\xE2\x9A\xA0\xEF\xB8\x8F [limit] too big\nUsage: /notes <limit>");
}
