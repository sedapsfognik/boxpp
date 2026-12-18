// The Risk Manager's review: actor ids, comment parsing and the stored envelope (today's
// WithdrawalAPI.cpp:63-283).

#include "logic/withdrawals/ReviewComments.hpp"

#include "generated/cpp/models/withdrawals/ReviewCommentValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/withdrawals/TerminalResponse.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace
{

using billing::withdrawals::getActorTgIdOfText;
using billing::withdrawals::getReviewEnvelope;
using billing::withdrawals::getTgManagerIdOfJson;
using billing::withdrawals::parseManagerComment;

const std::string rejected = "WithdrawalRejectedByRiskManager";

ReviewComment parsedOrFail(const std::string& json)
{
  const boxpp::ServiceResult<std::optional<ReviewComment>> parsed = parseManagerComment(json, rejected);
  EXPECT_TRUE(parsed.ok());
  EXPECT_TRUE(parsed.value && parsed.value->has_value());
  return parsed.value && *parsed.value ? **parsed.value
                                       : billing::expectValid(ReviewCommentValidator::create({
                                                                .tg_manager_id = std::nullopt,
                                                                .text          = "parse failed",
                                                                .canonical     = "{}",
                                                              }),
                                                              "ReviewComment");
}

nlohmann::json getJson(const std::string& text)
{
  return nlohmann::json::parse(text, nullptr, false);
}

} // namespace

TEST(ReviewCommentsTest, ActorIdAsStoullReadsIt)
{
  EXPECT_EQ(getActorTgIdOfText("123"), std::optional<std::uint64_t>(123));
  EXPECT_EQ(getActorTgIdOfText("  +42abc"), std::optional<std::uint64_t>(42));
  EXPECT_EQ(getActorTgIdOfText(""), std::nullopt);
  EXPECT_EQ(getActorTgIdOfText("abc"), std::nullopt);
  EXPECT_EQ(getActorTgIdOfText("-5"), std::nullopt);
  EXPECT_EQ(getActorTgIdOfText("99999999999999999999"), std::nullopt);
}

TEST(ReviewCommentsTest, ManagerIdFromJson)
{
  EXPECT_EQ(getTgManagerIdOfJson("7"), std::optional<std::uint64_t>(7));
  EXPECT_EQ(getTgManagerIdOfJson(R"("15")"), std::optional<std::uint64_t>(15));
  EXPECT_EQ(getTgManagerIdOfJson("-1"), std::nullopt);
  EXPECT_EQ(getTgManagerIdOfJson("true"), std::nullopt);
  EXPECT_EQ(getTgManagerIdOfJson("not json"), std::nullopt);
}

TEST(ReviewCommentsTest, PlainText)
{
  const ReviewComment comment = parsedOrFail(R"("player is a fraudster")");
  EXPECT_EQ(comment.text(), "player is a fraudster");
  EXPECT_EQ(comment.tg_manager_id(), std::nullopt);
  EXPECT_EQ(getJson(comment.canonical()), getJson(R"({"entries":[{"op":"WithdrawalRejectedByRiskManager","text":"player is a fraudster"}]})"));
  EXPECT_EQ(getJson(parsedOrFail(R"("")").canonical()), getJson(R"({"entries":[]})"));
}

TEST(ReviewCommentsTest, EntriesTheLastObjectIsTheLatest)
{
  const ReviewComment comment = parsedOrFail(R"({"entries":[{"text":"first","tg_manager_id":"5"},{"text":"second","tg_manager_id":"9","op":"x"},3]})");
  EXPECT_EQ(comment.text(), "second");
  EXPECT_EQ(comment.tg_manager_id(), std::optional<std::uint64_t>(9));
  EXPECT_EQ(getJson(comment.canonical()),
            getJson(R"({"entries":[{"text":"first","tg_manager_id":"5"},{"text":"second","tg_manager_id":9,"op":"WithdrawalRejectedByRiskManager"},3]})"));
}

TEST(ReviewCommentsTest, EntriesWithoutAnObjectAreNoComment)
{
  const boxpp::ServiceResult<std::optional<ReviewComment>> parsed = parseManagerComment(R"({"entries":[1,"two"]})", rejected);
  ASSERT_TRUE(parsed.ok());
  EXPECT_FALSE(parsed.value->has_value());
  const ReviewComment empty = parsedOrFail(R"({"entries":[]})");
  EXPECT_EQ(empty.text(), "");
}

TEST(ReviewCommentsTest, ObjectWithoutEntries)
{
  const ReviewComment comment = parsedOrFail(R"({"text":"duplicate account","tg_manager_id":77})");
  EXPECT_EQ(comment.tg_manager_id(), std::optional<std::uint64_t>(77));
  EXPECT_EQ(getJson(comment.canonical()), getJson(R"({"entries":[{"op":"WithdrawalRejectedByRiskManager","text":"duplicate account","tg_manager_id":77}]})"));
  EXPECT_EQ(getJson(parsedOrFail(R"({"note":"x"})").canonical()), getJson(R"({"entries":[]})"));
}

TEST(ReviewCommentsTest, OtherJsonIsNoComment)
{
  EXPECT_FALSE(parseManagerComment("42", rejected).value->has_value());
  EXPECT_FALSE(parseManagerComment("[1]", rejected).value->has_value());
  EXPECT_FALSE(parseManagerComment("null", rejected).value->has_value());
}

TEST(ReviewCommentsTest, TextThatIsNotAStringIsRefused)
{
  const boxpp::ServiceResult<std::optional<ReviewComment>> parsed = parseManagerComment(R"({"text":5})", rejected);
  ASSERT_FALSE(parsed.ok());
  EXPECT_EQ(parsed.error->code(), std::optional<std::string>("WithdrawalInsufficientData"));
}

TEST(ReviewCommentsTest, EnvelopeNamesTheActorOnEveryEntry)
{
  const ReviewComment comment      = parsedOrFail(R"({"entries":[{"text":"a"},{"text":"b","tg_manager_id":3}]})");
  const std::string reviewEnvelope = getReviewEnvelope(billing_api::RiskManagerReviewAction::Rejected, comment, 77);
  EXPECT_EQ(getJson(reviewEnvelope),
            getJson(R"({"entries":[{"text":"a","tg_manager_id":77},{"text":"b","tg_manager_id":3,"op":"WithdrawalRejectedByRiskManager"}],)"
                    R"("stage":"risk_manager_review","action":"REJECTED","source":"support_bot","terminal":true,"actor_tg_id":77})"));
  EXPECT_TRUE(billing::withdrawals::isTerminalRiskResponse(reviewEnvelope));
  const nlohmann::json anonymous = getJson(getReviewEnvelope(billing_api::RiskManagerReviewAction::Approved, comment, std::nullopt));
  EXPECT_FALSE(anonymous.contains("actor_tg_id"));
  EXPECT_EQ(anonymous.at("action"), "APPROVED");
}

TEST(ReviewCommentsTest, OperationsAndRequiredComments)
{
  EXPECT_EQ(billing::withdrawals::getReviewOperation(billing_api::RiskManagerReviewAction::Approved), "WithdrawalApprovedByRiskManager");
  EXPECT_EQ(billing::withdrawals::getReviewOperation(billing_api::RiskManagerReviewAction::Cancelled), "WithdrawalCancelledByRiskManager");
  EXPECT_FALSE(billing::withdrawals::reviewNeedsComment(billing_api::RiskManagerReviewAction::Approved));
  EXPECT_TRUE(billing::withdrawals::reviewNeedsComment(billing_api::RiskManagerReviewAction::Rejected));
  EXPECT_TRUE(billing::withdrawals::reviewNeedsComment(billing_api::RiskManagerReviewAction::Cancelled));
}
