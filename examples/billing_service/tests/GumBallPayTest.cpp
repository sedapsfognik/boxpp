#include "billing/providers/gumballpay/GumBallPayCards.hpp"
#include "billing/providers/gumballpay/GumBallPayPaynet.hpp"
#include "billing/providers/gumballpay/GumBallPaySignature.hpp"
#include "billing/providers/gumballpay/GumBallPayStatusMap.hpp"

#include <map>
#include <optional>
#include <string>

#include <gtest/gtest.h>

namespace
{

using billing::providers::gumballpay::answerJson;
using billing::providers::gumballpay::cardMaskOf;
using billing::providers::gumballpay::modelKeys;
using billing::providers::gumballpay::multipartBody;
using billing::providers::gumballpay::orderControl;
using billing::providers::gumballpay::parseAnswer;
using billing::providers::gumballpay::saleFormControl;
using billing::providers::gumballpay::transactionTypeOf;
using billing_api::TransactionType;

constexpr std::string_view uuid = "a31e410c-9c7f-4713-9f4b-396843129f62";

TEST(GumBallPayTest, theSaleFormControlTakesTheAmountInMinorUnits)
{
  // sha1("1234" + uuid + "1000" + "player@example.com" + "controlkey")
  const std::optional<std::string> control = saleFormControl("1234", uuid, 1000, "player@example.com", "controlkey");
  ASSERT_TRUE(control.has_value());
  EXPECT_EQ(*control, "d545db6b1ce44b60d59bb574d59e2204f30f18ec");
}

TEST(GumBallPayTest, theOrderControlStartsWithTheLogin)
{
  // sha1("merchantlogin" + uuid + "90210" + "controlkey")
  const std::optional<std::string> control = orderControl("merchantlogin", uuid, "90210", "controlkey");
  ASSERT_TRUE(control.has_value());
  EXPECT_EQ(*control, "5dbd077aa6d229af8ecb1529354565c42f59dd65");
}

TEST(GumBallPayTest, anAnswerIsSplitWithoutDecoding)
{
  const billing::Outcome<std::map<std::string, std::string>> answer =
    parseAnswer("type=async-form-response\n&paynet-order-id=90210&redirect-url=https%3A%2F%2Fpay.example.com%2Fform%3Fid%3D1&serial-number=a=b");
  ASSERT_TRUE(answer.ok());
  EXPECT_EQ(answer.value->at("type"), "async-form-response");
  EXPECT_EQ(answer.value->at("paynet-order-id"), "90210");
  EXPECT_EQ(answer.value->at("redirect-url"), "https%3A%2F%2Fpay.example.com%2Fform%3Fid%3D1");
  // The value is everything after the first '='.
  EXPECT_EQ(answer.value->at("serial-number"), "a=b");
}

TEST(GumBallPayTest, everyWhitespaceIsRemovedAsToday)
{
  // Bug #9, kept: spaces inside values are lost.
  const billing::Outcome<std::map<std::string, std::string>> answer = parseAnswer("type=validation-error&error-message=Invalid amount value\n");
  ASSERT_TRUE(answer.ok());
  EXPECT_EQ(answer.value->at("error-message"), "Invalidamountvalue");
}

TEST(GumBallPayTest, aPairWithoutEqualsCannotBeParsed)
{
  const billing::Outcome<std::map<std::string, std::string>> answer = parseAnswer("type=status-response&garbage");
  ASSERT_FALSE(answer.ok());
  EXPECT_EQ(answer.failure->code(), std::optional<std::string>("DepositFailToParseStatusResponse"));
  EXPECT_EQ(answer.failure->description(), "garbage");
  EXPECT_FALSE(parseAnswer("").ok());
}

TEST(GumBallPayTest, hyphenatedKeysBecomeModelFields)
{
  const std::map<std::string, std::string> fields = modelKeys({{"paynet-order-id", "1"}, {"last-four-digits", "1111"}, {"type", "status-response"}});
  EXPECT_EQ(fields.at("paynet_order_id"), "1");
  EXPECT_EQ(fields.at("last_four_digits"), "1111");
  EXPECT_EQ(fields.at("type"), "status-response");
}

TEST(GumBallPayTest, theStoredAnswerIsAJsonObject)
{
  EXPECT_EQ(answerJson({{"type", "status-response"}, {"amount", "10.29"}}), R"({"amount":"10.29","type":"status-response"})");
}

TEST(GumBallPayTest, onlyASixteenDigitCardHasAMask)
{
  EXPECT_EQ(cardMaskOf("4111111111111111"), std::optional<std::string>("411111+1111"));
  EXPECT_EQ(cardMaskOf("411111111111111"), std::nullopt);
  EXPECT_EQ(cardMaskOf("4111111111111111111"), std::nullopt);
}

TEST(GumBallPayTest, statusesMapToTodaysRows)
{
  EXPECT_EQ(transactionTypeOf("approved"), std::optional<TransactionType>(TransactionType::DepositWebhookApprovedByPaymentProvider));
  EXPECT_EQ(transactionTypeOf("declined"), std::optional<TransactionType>(TransactionType::DepositWebhookDeclinedByPaymentProvider));
  EXPECT_EQ(transactionTypeOf("error"), std::optional<TransactionType>(TransactionType::DepositWebhookDeclinedByPaymentProvider));
  EXPECT_EQ(transactionTypeOf("filtered"), std::optional<TransactionType>(TransactionType::DepositWebhookDeclinedByPaymentProvider));
  EXPECT_EQ(transactionTypeOf("processing"), std::nullopt);
  EXPECT_EQ(transactionTypeOf("unknown"), std::nullopt);
  EXPECT_EQ(transactionTypeOf("Approved"), std::nullopt);
  EXPECT_EQ(transactionTypeOf(""), std::nullopt);
}

TEST(GumBallPayTest, aFormIsOnePartPerFieldInOrder)
{
  EXPECT_EQ(multipartBody({{"login", "merchant"}, {"control", "abc"}}, "XyZ"),
            "--XyZ\r\nContent-Disposition: form-data; name=\"control\"\r\n\r\nabc\r\n"
            "--XyZ\r\nContent-Disposition: form-data; name=\"login\"\r\n\r\nmerchant\r\n"
            "--XyZ--\r\n");
}

} // namespace
