// UnityFinance's pure parts: the SHA-256/base64 signature over the sorted ik_ values (with today's test
// vector, UnityFinancePpTests.cpp:10-40), the webhook's check ('+' as ' ' in the named fields, the second
// decode of ik_sign), the status map (UnityFinancePp.cpp:326-388), the payment method of a platform
// (UnityFinancePp.cpp:124-134) and the multipart body (UnityFinancePp.cpp:472-478).

#include "billing/providers/unityfinance/UnityFinanceProcessCall.hpp"
#include "billing/providers/unityfinance/UnityFinanceSignature.hpp"
#include "billing/providers/unityfinance/UnityFinanceStatuses.hpp"
#include "billing/transport/FormEncoding.hpp"

#include <map>
#include <optional>
#include <string>

#include <gtest/gtest.h>

namespace
{

// Today's test's fields (UnityFinancePpTests.cpp:12-24) with a made-up key, checkout, e-mail and hosts (today's stay
// out of this repository); the algorithm reproduces today's vector with today's values.
const std::string testSecretKey = "made-up-unityfinance-key-for-tests";

std::map<std::string, std::string> todaysRequest()
{
  return std::map<std::string, std::string>{
    {"ik_act", "process"},
    {"ik_ia_u", "https://billing.example.com/unityfinance/deposit_webhook"},
    {"ik_am", "2"},
    {"ik_co_id", "000000000000000000000001"},
    {"ik_cur", "EUR"},
    {"ik_pm_no", "f25ea673-1569-47d3-8c41-19a3a132d956"},
    {"ik_desc", "Deposit to PokerCasta"},
    {"ik_result_url", "https://www.example.com/depositresult?order_id=f25ea673-1569-47d3-8c41-19a3a132d956"},
    {"ik_payment_method", "gpay"},
    {"ik_payment_currency", "EUR"},
    {"ik_customer_email", "player@example.com"},
  };
}

} // namespace

TEST(UnityFinanceTest, signsTodaysVector)
{
  EXPECT_EQ(billing::providers::unityfinance::unityFinanceSignature(todaysRequest(), testSecretKey),
            std::optional<std::string>("XlDYymtdppUR3WOaaGnq9yo3t+OxLdQAba8XsEytNEc="));
}

TEST(UnityFinanceTest, signsNeitherTheSignatureNorTheTestFlagNorOtherFields)
{
  std::map<std::string, std::string> fields = todaysRequest();
  fields.insert_or_assign("ik_sign", "anything");
  fields.insert_or_assign("is_test", "true");
  fields.insert_or_assign("platform", "ios");
  EXPECT_EQ(billing::providers::unityfinance::unityFinanceSignature(fields, testSecretKey),
            std::optional<std::string>("XlDYymtdppUR3WOaaGnq9yo3t+OxLdQAba8XsEytNEc="));
}

TEST(UnityFinanceTest, acceptsAWebhookSignedOverItsSpacedFields)
{
  // UnityFinance signs "Deposit to PokerCasta" and sends it with '+' for the spaces; the whole-body decode
  // leaves them, the check turns them back. ik_sign arrives percent-encoded once more ('+' → %2B, '=' → %3D).
  std::map<std::string, std::string> fields = todaysRequest();
  fields.insert_or_assign("ik_inv_st", "success");
  fields.insert_or_assign("is_test", "true");
  fields.insert_or_assign("ik_desc", "Deposit+to+PokerCasta");
  fields.insert_or_assign("ik_sign", billing::percentEncode("eSd2DqRupM8q5miTztrNjVMgkGNJ+ULsPpAwP7yf7Hc="));
  EXPECT_TRUE(billing::providers::unityfinance::unityFinanceWebhookSigned(fields, testSecretKey));
}

TEST(UnityFinanceTest, refusesAWebhookWithAChangedOrMissingSignature)
{
  std::map<std::string, std::string> fields = todaysRequest();
  fields.insert_or_assign("ik_inv_st", "success");
  fields.insert_or_assign("ik_desc", "Deposit+to+PokerCasta");
  fields.insert_or_assign("ik_sign", "eSd2DqRupM8q5miTztrNjVMgkGNJ+ULsPpAwP7yf7Hc=");
  fields.insert_or_assign("ik_am", "2000");
  EXPECT_FALSE(billing::providers::unityfinance::unityFinanceWebhookSigned(fields, testSecretKey));
  fields.erase("ik_sign");
  EXPECT_FALSE(billing::providers::unityfinance::unityFinanceWebhookSigned(fields, testSecretKey));
}

TEST(UnityFinanceTest, mapsStatusesAsToday)
{
  using billing::providers::unityfinance::depositRowTypeOf;
  EXPECT_EQ(depositRowTypeOf("success").value, std::optional(billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider));
  EXPECT_EQ(depositRowTypeOf("canceled").value, std::optional(billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider));
  EXPECT_EQ(depositRowTypeOf("on_review").value, std::optional(billing_api::TransactionType::DepositWebhookQueuedByPaymentProvider));
  EXPECT_EQ(depositRowTypeOf("blocked").value, std::optional(billing_api::TransactionType::DepositWebhookDispute));
  EXPECT_EQ(depositRowTypeOf("wait_accept").value, std::optional(billing_api::TransactionType::DepositWebhookAwaitFiatSent));
  EXPECT_EQ(depositRowTypeOf("process").value, std::optional(billing_api::TransactionType::DepositWebhookAwaitFiatReceived));
  EXPECT_EQ(depositRowTypeOf("expired").value, std::optional(billing_api::TransactionType::DepositLinkExpired));
}

TEST(UnityFinanceTest, refusesTheStatusesTodayRefuses)
{
  using billing::providers::unityfinance::depositRowTypeOf;
  for (const char* const status :
       {"new", "chargeback", "refunded", "chargebacked", "refund", "partial_refunded", "corrected", "", "Success", "SUCCESS", "Invalid"})
  {
    const billing::Outcome<billing_api::TransactionType> mapped = depositRowTypeOf(status);
    ASSERT_FALSE(mapped.ok()) << status;
    EXPECT_EQ(mapped.failure->code(), std::optional<std::string>("IncorrectDepositWebhookStatus")) << status;
  }
}

TEST(UnityFinanceTest, paysWithApplePayOnlyFromApplePlatforms)
{
  using billing::providers::unityfinance::paymentMethodOf;
  for (const char* const platform : {"ios", "macos", "osx", "apple computer, inc."})
  {
    EXPECT_EQ(paymentMethodOf(std::string(platform)), billing_api::UnityFinancePaymentMethod::ApplePay) << platform;
  }
  for (const char* const platform : {"android", "windows", "IOS", "Ios", "MacOS", ""})
  {
    EXPECT_EQ(paymentMethodOf(std::string(platform)), billing_api::UnityFinancePaymentMethod::GooglePay) << platform;
  }
  EXPECT_EQ(paymentMethodOf(std::nullopt), billing_api::UnityFinancePaymentMethod::GooglePay);
}

TEST(UnityFinanceTest, buildsTodaysMultipartBodyWithoutAClosingLine)
{
  const std::map<std::string, std::string> fields{
    {"ik_am", "10.00"},
    {"ik_act", "process"},
  };
  EXPECT_EQ(billing::providers::unityfinance::processBody(fields, "XyZ"),
            "--XyZ\r\nContent-Disposition: form-data; name=\"ik_act\"\r\n\r\nprocess\r\n"
            "--XyZ\r\nContent-Disposition: form-data; name=\"ik_am\"\r\n\r\n10.00\r\n");
}
