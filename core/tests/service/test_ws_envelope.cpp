// boxpp/service/WsEnvelope.hpp — the {"type_id", "id", "data"} envelope of
// WebSocket messages, its replies and its errors.

#include <boxpp/service/WsEnvelope.hpp>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <string>
#include <variant>

namespace
{

boxpp::WsMessage parsed(const std::string& text)
{
  auto r = boxpp::parseWsEnvelope(text);
  EXPECT_TRUE(std::holds_alternative<boxpp::WsMessage>(r)) << text;
  return std::holds_alternative<boxpp::WsMessage>(r) ? std::get<boxpp::WsMessage>(r) : boxpp::WsMessage{};
}

boxpp::WsEnvelopeError rejected(const std::string& text)
{
  auto r = boxpp::parseWsEnvelope(text);
  EXPECT_TRUE(std::holds_alternative<boxpp::WsEnvelopeError>(r)) << text;
  return std::holds_alternative<boxpp::WsEnvelopeError>(r) ? std::get<boxpp::WsEnvelopeError>(r) : boxpp::WsEnvelopeError{};
}

} // namespace

TEST(WsEnvelopeTest, ParsesTypeIdIdAndData)
{
  const auto m = parsed(R"({"type_id": 2, "id": "17", "data": {"public_id": "x"}})");
  EXPECT_EQ(m.typeId, 2u);
  ASSERT_TRUE(m.id.has_value());
  EXPECT_EQ(*m.id, "17");
  EXPECT_EQ(nlohmann::json::parse(m.data), nlohmann::json({ { "public_id", "x" } }));
}

TEST(WsEnvelopeTest, IdAndDataAreOptional)
{
  const auto m = parsed(R"({"type_id": 1})");
  EXPECT_FALSE(m.id.has_value());
  EXPECT_EQ(m.data, "{}");
  EXPECT_EQ(parsed(R"({"type_id": 1, "id": 42})").id, nlohmann::json(42)); // a numeric id is kept as a number
}

TEST(WsEnvelopeTest, RejectsWhatIsNotAnEnvelope)
{
  EXPECT_NE(rejected("ping").message.find("JSON object"), std::string::npos);
  EXPECT_NE(rejected("[1, 2]").message.find("JSON object"), std::string::npos);
  EXPECT_NE(rejected(R"({"data": {}})").message.find("'type_id' is missing"), std::string::npos);
  for (const char* bad : { R"({"type_id": 0})", R"({"type_id": -1})", R"({"type_id": 1.5})", R"({"type_id": "1"})",
                           R"({"type_id": 4294967296})" })
  {
    EXPECT_NE(rejected(bad).message.find("positive integer"), std::string::npos) << bad;
  }
  EXPECT_NE(rejected(R"({"type_id": 1, "id": {}})").message.find("'id'"), std::string::npos);
  EXPECT_NE(rejected(R"({"type_id": 1, "data": [1]})").message.find("'data'"), std::string::npos);
}

TEST(WsEnvelopeTest, RejectionKeepsWhatCouldBeRead)
{
  // so the error reply can still be matched to the request
  const auto e = rejected(R"({"type_id": 3, "id": "a", "data": "x"})");
  EXPECT_EQ(e.typeId, 3u);
  EXPECT_EQ(e.id, nlohmann::json("a"));
}

TEST(WsEnvelopeTest, ReplyCarriesTypeIdIdAndData)
{
  const auto m = parsed(R"({"type_id": 2, "id": "17", "data": {}})");
  EXPECT_EQ(nlohmann::json::parse(boxpp::wsReply(m, R"({"text":"hi"})")),
            nlohmann::json::parse(R"({"type_id": 2, "id": "17", "data": {"text": "hi"}})"));
  const auto noId = parsed(R"({"type_id": 1})");
  EXPECT_EQ(boxpp::wsReply(noId, "{}"), R"({"type_id":1,"data":{}})");
}

TEST(WsEnvelopeTest, ErrorReply)
{
  EXPECT_EQ(nlohmann::json::parse(boxpp::wsError(2, nlohmann::json(17), 404, "no note")),
            nlohmann::json::parse(R"({"type_id": 2, "id": 17, "error": {"code": 404, "message": "no note"}})"));
  EXPECT_EQ(nlohmann::json::parse(boxpp::wsError(std::nullopt, std::nullopt, 400, "bad")),
            nlohmann::json::parse(R"({"error": {"code": 400, "message": "bad"}})"));
}
