// The Telegram Bot API models (service/telegram/*.yaml): what TgBotClient sends
// and reads, through their generated validators. The answers are shaped like
// Telegram's, with the fields boxpp doesn't read left in.

#include <cstdint>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/model/NestedJson.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <telegram/TelegramAnswerValidator.hpp>
#include <telegram/TelegramBotCommandValidator.hpp>
#include <telegram/TelegramMeValidator.hpp>
#include <telegram/TelegramSendMessageValidator.hpp>
#include <telegram/TelegramSetMyCommandsValidator.hpp>
#include <telegram/TelegramUpdatesValidator.hpp>

namespace
{

TEST(TelegramModelsTest, UpdatesKeepWhatTheClientReads)
{
  const std::string answer    = R"({"ok": true, "result": [
    {"update_id": 900000001,
     "message": {"message_id": 7, "date": 1765400000,
                 "from": {"id": 4242, "is_bot": false, "first_name": "Ann", "username": "ann", "language_code": "en"},
                 "chat": {"id": -1001234567890, "title": "Group", "type": "supergroup"},
                 "text": "/start@demo_bot hello", "entities": [{"type": "bot_command", "offset": 0, "length": 15}]}},
    {"update_id": 900000002,
     "edited_message": {"message_id": 7, "chat": {"id": 1, "type": "private"}, "text": "edited"}},
    {"update_id": 900000003,
     "message": {"message_id": 8, "chat": {"id": 4243, "type": "private"}, "photo": [{"file_id": "x"}]}}
  ]})";
  const auto [updates, error] = TelegramUpdatesValidator::create<boxpp::NlohmannJsonReader>(answer);
  ASSERT_TRUE(updates) << error.value_or("");
  EXPECT_TRUE(updates->ok());
  ASSERT_TRUE(updates->result().has_value());
  ASSERT_EQ(updates->result()->size(), 3u);

  const auto& results        = *updates->result();
  const auto* const firstPtr = boxpp::elementAt(results, 0);
  const auto* const edited   = boxpp::elementAt(results, 1);
  const auto* const photoPtr = boxpp::elementAt(results, 2);
  ASSERT_NE(firstPtr, nullptr);
  ASSERT_NE(edited, nullptr);
  ASSERT_NE(photoPtr, nullptr);

  const auto& first = *firstPtr;
  EXPECT_EQ(first.update_id(), 900000001);
  ASSERT_TRUE(first.message().has_value());
  EXPECT_EQ(first.message()->chat().id(), -1001234567890);
  ASSERT_TRUE(first.message()->from().has_value());
  EXPECT_EQ(first.message()->from()->id(), 4242);
  EXPECT_EQ(first.message()->from()->username().value_or(""), "ann");
  EXPECT_EQ(first.message()->text().value_or(""), "/start@demo_bot hello");

  EXPECT_FALSE(edited->message().has_value()); // an edited message: only the offset moves

  const auto& photo = *photoPtr;
  ASSERT_TRUE(photo.message().has_value());
  EXPECT_FALSE(photo.message()->text().has_value());
  EXPECT_FALSE(photo.message()->from().has_value());
}

TEST(TelegramModelsTest, AnErrorAnswerCarriesItsDescription)
{
  const auto [me, error] =
    TelegramMeValidator::create<boxpp::NlohmannJsonReader>(std::string(R"({"ok": false, "error_code": 401, "description": "Unauthorized"})"));
  ASSERT_TRUE(me) << error.value_or("");
  EXPECT_FALSE(me->ok());
  EXPECT_FALSE(me->result().has_value());
  EXPECT_EQ(me->description().value_or(""), "Unauthorized");
}

TEST(TelegramModelsTest, WhatIsNotAnAnswerIsAnError)
{
  for (const std::string text : {"<html>502 Bad Gateway</html>", "[]", R"({"result": true})", R"({"ok": "yes"})"})
  {
    const auto [answer, error] = TelegramAnswerValidator::create<boxpp::NlohmannJsonReader>(text);
    EXPECT_FALSE(answer) << text;
    EXPECT_TRUE(error.has_value()) << text;
  }
  const auto [me, error] = TelegramMeValidator::create<boxpp::NlohmannJsonReader>(std::string(R"({"ok": true, "result": {"id": "not a number"}})"));
  EXPECT_FALSE(me);
  EXPECT_TRUE(error.has_value());
}

TEST(TelegramModelsTest, RequestsAreWrittenAsTheBotApiTakesThem)
{
  const auto [send, sendError] = TelegramSendMessageValidator::create(-1001234567890, "hi \"there\"");
  ASSERT_TRUE(send) << sendError.value_or("");
  const auto sendJson = boxpp::writeNestedJson(
    [&send](boxpp::IDataWriter& writer)
    {
      return TelegramSendMessageValidator::write(*send, writer);
    });
  ASSERT_TRUE(sendJson.data.has_value()) << sendJson.error.value_or("");
  EXPECT_EQ(nlohmann::json::parse(*sendJson.data), (nlohmann::json{{"chat_id", -1001234567890}, {"text", "hi \"there\""}}));

  const auto [start, startError] = TelegramBotCommandValidator::create("start", "Say hello");
  ASSERT_TRUE(start) << startError.value_or("");
  const auto [menu, menuError] = TelegramSetMyCommandsValidator::create(std::vector<TelegramBotCommand>{*start});
  ASSERT_TRUE(menu) << menuError.value_or("");
  const auto menuJson = boxpp::writeNestedJson(
    [&menu](boxpp::IDataWriter& writer)
    {
      return TelegramSetMyCommandsValidator::write(*menu, writer);
    });
  ASSERT_TRUE(menuJson.data.has_value()) << menuJson.error.value_or("");
  EXPECT_EQ(nlohmann::json::parse(*menuJson.data), (nlohmann::json{{"commands", {{{"command", "start"}, {"description", "Say hello"}}}}}));
}

} // namespace
