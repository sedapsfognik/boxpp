#include "psps/gumballpay/GumBallPayCards.hpp"
#include "psps/gumballpay/GumBallPayPaynet.hpp"
#include "psps/gumballpay/GumBallPaySignature.hpp"
#include "psps/gumballpay/GumBallPayStatusMap.hpp"

#include <map>
#include <optional>
#include <string>

#include <gtest/gtest.h>

namespace
{

using billing::psps::gumballpay::answerJson;
using billing::psps::gumballpay::getCardMask;
using billing::psps::gumballpay::getModelKeys;
using billing::psps::gumballpay::getMultipartBody;
using billing::psps::gumballpay::getOrderControl;
using billing::psps::gumballpay::getSaleFormControl;
using billing::psps::gumballpay::getTransactionType;
using billing::psps::gumballpay::parseAnswer;
using billing_api::TransactionType;

constexpr std::string_view uuid = "a31e410c-9c7f-4713-9f4b-396843129f62";

TEST(GumBallPayTest, theSaleFormControlTakesTheAmountInMinorUnits)
{
  // sha1("1234" + uuid + "1000" + "player@example.com" + "controlkey")
  const std::optional<std::string> saleFormControl = getSaleFormControl("1234", uuid, 1000, "player@example.com", "controlkey");
  ASSERT_TRUE(saleFormControl.has_value());
  EXPECT_EQ(*saleFormControl, "d545db6b1ce44b60d59bb574d59e2204f30f18ec");
}

TEST(GumBallPayTest, theOrderControlStartsWithTheLogin)
{
  // sha1("merchantlogin" + uuid + "90210" + "controlkey")
  const std::optional<std::string> orderControl = getOrderControl("merchantlogin", uuid, "90210", "controlkey");
  ASSERT_TRUE(orderControl.has_value());
  EXPECT_EQ(*orderControl, "5dbd077aa6d229af8ecb1529354565c42f59dd65");
}

TEST(GumBallPayTest, anAnswerIsSplitWithoutDecoding)
{
  const boxpp::ServiceResult<std::map<std::string, std::string>> answer =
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
  const boxpp::ServiceResult<std::map<std::string, std::string>> answer = parseAnswer("type=validation-error&error-message=Invalid amount value\n");
  ASSERT_TRUE(answer.ok());
  EXPECT_EQ(answer.value->at("error-message"), "Invalidamountvalue");
}

TEST(GumBallPayTest, aPairWithoutEqualsCannotBeParsed)
{
  const boxpp::ServiceResult<std::map<std::string, std::string>> answer = parseAnswer("type=status-response&garbage");
  ASSERT_FALSE(answer.ok());
  EXPECT_EQ(answer.error->code(), std::optional<std::string>("DepositFailToParseStatusResponse"));
  EXPECT_EQ(answer.error->message(), "garbage");
  EXPECT_FALSE(parseAnswer("").ok());
}

TEST(GumBallPayTest, hyphenatedKeysBecomeModelFields)
{
  const std::map<std::string, std::string> modelKeys = getModelKeys({{"paynet-order-id", "1"}, {"last-four-digits", "1111"}, {"type", "status-response"}});
  EXPECT_EQ(modelKeys.at("paynet_order_id"), "1");
  EXPECT_EQ(modelKeys.at("last_four_digits"), "1111");
  EXPECT_EQ(modelKeys.at("type"), "status-response");
}

TEST(GumBallPayTest, theStoredAnswerIsAJsonObject)
{
  EXPECT_EQ(answerJson({{"type", "status-response"}, {"amount", "10.29"}}), R"({"amount":"10.29","type":"status-response"})");
}

TEST(GumBallPayTest, onlyASixteenDigitCardHasAMask)
{
  EXPECT_EQ(getCardMask("4111111111111111"), std::optional<std::string>("411111+1111"));
  EXPECT_EQ(getCardMask("411111111111111"), std::nullopt);
  EXPECT_EQ(getCardMask("4111111111111111111"), std::nullopt);
}

TEST(GumBallPayTest, statusesMapToTodaysRows)
{
  EXPECT_EQ(getTransactionType("approved"), std::optional<TransactionType>(TransactionType::DepositWebhookApprovedByPaymentProvider));
  EXPECT_EQ(getTransactionType("declined"), std::optional<TransactionType>(TransactionType::DepositWebhookDeclinedByPaymentProvider));
  EXPECT_EQ(getTransactionType("error"), std::optional<TransactionType>(TransactionType::DepositWebhookDeclinedByPaymentProvider));
  EXPECT_EQ(getTransactionType("filtered"), std::optional<TransactionType>(TransactionType::DepositWebhookDeclinedByPaymentProvider));
  EXPECT_EQ(getTransactionType("processing"), std::nullopt);
  EXPECT_EQ(getTransactionType("unknown"), std::nullopt);
  EXPECT_EQ(getTransactionType("Approved"), std::nullopt);
  EXPECT_EQ(getTransactionType(""), std::nullopt);
}

TEST(GumBallPayTest, aFormIsOnePartPerFieldInOrder)
{
  EXPECT_EQ(getMultipartBody({{"login", "merchant"}, {"control", "abc"}}, "XyZ"),
            "--XyZ\r\nContent-Disposition: form-data; name=\"control\"\r\n\r\nabc\r\n"
            "--XyZ\r\nContent-Disposition: form-data; name=\"login\"\r\n\r\nmerchant\r\n"
            "--XyZ--\r\n");
}

} // namespace
