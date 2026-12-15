// Interkassa's pure parts: the MD5/base64 SCI signature over the sorted ik_ values and the webhook's check
// over every field (InterkassaP2PPp.cpp:1096-1154), the webhook body decoded as today (split_query of the
// decoded body, DepositAPI.cpp:1251), the checkouts (getCheckout, InterkassaP2PPp.cpp:1675-1693) and
// today's decision after a payout (InterkassaP2PPp.cpp:563-607). Today's tests pin no signature vector; the
// vectors here are the fields of today's deposit test (InterkassaPpTests.cpp:63-77), signed by an
// independent implementation of the algorithm (Python's hashlib) with today's test key.

#include "billing/core/ExpectValid.hpp"
#include "billing/providers/interkassa/DecodedBodyForm.hpp"
#include "billing/providers/interkassa/InterkassaCheckouts.hpp"
#include "billing/providers/interkassa/InterkassaPayoutDecision.hpp"
#include "billing/providers/interkassa/InterkassaSignature.hpp"
#include "billing/transport/FormEncoding.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/models/providers/InterkassaCheckoutValidator.hpp"
#include "generated/cpp/models/providers/InterkassaPurseValidator.hpp"
#include "generated/cpp/models/providers/InterkassaSettingsValidator.hpp"
#include "generated/cpp/models/providers/InterkassaWithdrawAnswerValidator.hpp"
#include "generated/cpp/models/providers/InterkassaWithdrawalListValidator.hpp"

#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <gtest/gtest.h>

namespace
{

const std::string testSecretKey = "DummySecretKey";

std::map<std::string, std::string> todaysWebhook()
{
  return std::map<std::string, std::string>{
    {"ik_am", "421.00"},
    {"ik_co_id", "DummyCheckoutId"},
    {"ik_cur", "UAH"},
    {"ik_inv_st", "success"},
    {"ik_pm_no", "f25ea673-1569-47d3-8c41-19a3a132d956"},
    {"ik_trn_id", "8b0f3c1e-5a2d-4f6b-9c7e-1d2a3b4c5d6e"},
  };
}

billing_api::Url url(const std::string& text)
{
  const std::optional<billing_api::Url> made = billing_api::Url::create(text).value;
  if (!made)
  {
    boxpp::fatal("a test URL is not a Url");
  }
  return *made;
}

InterkassaCheckout checkout(const std::string& id, const std::vector<std::string>& geos, billing_api::Currency currency)
{
  return billing::expectValid(InterkassaCheckoutValidator::create(InterkassaCheckout::Fields{
                                .id        = id,
                                .geos      = geos,
                                .purse_ids = {billing::expectValid(InterkassaPurseValidator::create(InterkassaPurse::Fields{
                                                                     .currency = billing_api::toStringStd(currency),
                                                                     .id       = "purse-" + id,
                                                                   }),
                                                                   "InterkassaPurse")},
                              }),
                              "InterkassaCheckout");
}

InterkassaSettings settingsWith(const std::vector<InterkassaCheckout>& checkouts)
{
  return billing::expectValid(InterkassaSettingsValidator::create(InterkassaSettings::Fields{
                                .api_key                = "Basic test",
                                .secret_key             = "test",
                                .deposit_api_address    = url("https://sci.example.test"),
                                .deposit_description    = "Deposit",
                                .deposit_webhook_url    = url("https://billing.example.test/interkassa/deposit_webhook"),
                                .result_url             = url("https://www.example.test/depositresult?order_id="),
                                .withdrawal_api_address = url("https://api.example.test"),
                                .timeout                = std::chrono::milliseconds{30000},
                                .checkouts              = checkouts,
                              }),
                              "InterkassaSettings");
}

InterkassaWithdrawAnswer posted(const std::string& status)
{
  return billing::expectValid(InterkassaWithdrawAnswerValidator::create(InterkassaWithdrawAnswer::Fields{
                                .status  = status,
                                .code    = 0,
                                .message = "m",
                              }),
                              "InterkassaWithdrawAnswer");
}

InterkassaWithdrawalList found(const std::string& status)
{
  return billing::expectValid(InterkassaWithdrawalListValidator::create(InterkassaWithdrawalList::Fields{
                                .status = status,
                                .code   = 0,
                                .data   = std::nullopt,
                              }),
                              "InterkassaWithdrawalList");
}

} // namespace

TEST(InterkassaTest, signsOnlyTheIkFields)
{
  std::map<std::string, std::string> fields = todaysWebhook();
  EXPECT_EQ(billing::providers::interkassa::interkassaSignature(fields, testSecretKey), std::optional<std::string>("rP1B4SLOAM9du2NJ80BzuA=="));
  fields.insert_or_assign("is_test", "true");
  fields.insert_or_assign("platform", "ios");
  EXPECT_EQ(billing::providers::interkassa::interkassaSignature(fields, testSecretKey), std::optional<std::string>("rP1B4SLOAM9du2NJ80BzuA=="));
}

TEST(InterkassaTest, acceptsTodaysWebhook)
{
  std::map<std::string, std::string> fields = todaysWebhook();
  fields.insert_or_assign("ik_sign", billing::percentEncode("rP1B4SLOAM9du2NJ80BzuA=="));
  fields.insert_or_assign("is_test", "true");
  EXPECT_TRUE(billing::providers::interkassa::interkassaWebhookSigned(fields, testSecretKey));
}

TEST(InterkassaTest, signsEveryWebhookFieldButTheSignatureAndTheTestFlag)
{
  // The webhook's check signs non-ik_ fields too (bug B12), and turns '+' into ' ' in ik_desc.
  std::map<std::string, std::string> fields = todaysWebhook();
  fields.insert_or_assign("ik_desc", "Deposit+to+PokerCasta");
  fields.insert_or_assign("extra", "x");
  fields.insert_or_assign("is_test", "true");
  fields.insert_or_assign("ik_sign", "sqk8RT3F+4o+TMVhhWgZ9g==");
  EXPECT_TRUE(billing::providers::interkassa::interkassaWebhookSigned(fields, testSecretKey));
  fields.erase("extra");
  EXPECT_FALSE(billing::providers::interkassa::interkassaWebhookSigned(fields, testSecretKey));
}

TEST(InterkassaTest, refusesAWebhookWithoutASignature)
{
  EXPECT_FALSE(billing::providers::interkassa::interkassaWebhookSigned(todaysWebhook(), testSecretKey));
}

TEST(InterkassaTest, decodesTheWholeBodyBeforeSplittingIt)
{
  using billing::providers::interkassa::decodedBodyForm;
  const std::map<std::string, std::string> fields =
    decodedBodyForm("ik_desc=Deposit+to+PokerCasta&ik_sign=a%2Bb%3D%3D&ik_inv_crt=2024-01-01%2012%3A00&bare&k=1&k=2");
  EXPECT_EQ(fields.at("ik_desc"), "Deposit+to+PokerCasta");
  EXPECT_EQ(fields.at("ik_sign"), "a+b==");
  EXPECT_EQ(fields.at("ik_inv_crt"), "2024-01-01 12:00");
  EXPECT_EQ(fields.at("k"), "2");
  EXPECT_EQ(fields.count("bare"), 0U);
  // An encoded '&' splits after the decode, as today (bug B12).
  const std::map<std::string, std::string> split = decodedBodyForm("a=1%262&b=3");
  EXPECT_EQ(split.at("a"), "1");
  EXPECT_EQ(split.count("2"), 0U);
  EXPECT_EQ(split.at("b"), "3");
  // ';' separates where no '&' follows, as cpprest's split_query.
  const std::map<std::string, std::string> semicolons = decodedBodyForm("a=1;b=2");
  EXPECT_EQ(semicolons.at("a"), "1");
  EXPECT_EQ(semicolons.at("b"), "2");
  EXPECT_TRUE(decodedBodyForm("").empty());
}

TEST(InterkassaTest, picksTheLowestCheckoutOfAGeo)
{
  using billing::providers::interkassa::checkoutFor;
  using billing::providers::interkassa::purseFor;
  const InterkassaSettings settings = settingsWith({
    checkout("b-kz-br", {"kz", "br"}, billing_api::Currency::USD),
    checkout("c-ua", {"ua"}, billing_api::Currency::UAH),
    checkout("a-br", {"br"}, billing_api::Currency::USD),
  });
  ASSERT_TRUE(checkoutFor(settings, "br").has_value());
  EXPECT_EQ(checkoutFor(settings, "br")->id(), "a-br");
  EXPECT_EQ(checkoutFor(settings, "kz")->id(), "b-kz-br");
  EXPECT_FALSE(checkoutFor(settings, "UA").has_value());
  const std::optional<InterkassaCheckout> ukraine = checkoutFor(settings, "ua");
  ASSERT_TRUE(ukraine.has_value());
  EXPECT_FALSE(purseFor(*ukraine, billing_api::Currency::USD).has_value());
  EXPECT_EQ(purseFor(*ukraine, billing_api::Currency::UAH), std::optional<std::string>("purse-c-ua"));
}

TEST(InterkassaTest, acceptsAPayoutOnlyWhenBothCallsAreOk)
{
  using billing::providers::interkassa::payoutDecision;
  const InterkassaPayoutDecision accepted = payoutDecision(posted("ok"), "", found("ok"));
  EXPECT_TRUE(accepted.accepted());
  EXPECT_NE(accepted.text().find("\"status\":\"ok\""), std::string::npos);

  const InterkassaPayoutDecision refused = payoutDecision(posted("error"), "", found("ok"));
  EXPECT_FALSE(refused.accepted());
  EXPECT_NE(refused.text().find("\nwithdrawal request status is not \"ok\": \n"), std::string::npos);

  EXPECT_FALSE(payoutDecision(posted("ok"), "", found("error")).accepted());
  EXPECT_FALSE(payoutDecision(posted("ok"), "", std::nullopt).accepted());
}

TEST(InterkassaTest, declinesWithoutCrashingWhenThePostFailed)
{
  // Today both of these dereferenced the missing POST answer (bug B1).
  using billing::providers::interkassa::payoutDecision;
  const InterkassaPayoutDecision bothFailed = payoutDecision(std::nullopt, "withdrawal request failed: HTTP 0", std::nullopt);
  EXPECT_FALSE(bothFailed.accepted());
  EXPECT_EQ(bothFailed.text(), "\nwithdrawal request failed: HTTP 0");
  const InterkassaPayoutDecision postFailed = payoutDecision(std::nullopt, "withdrawal request failed: HTTP 0", found("ok"));
  EXPECT_FALSE(postFailed.accepted());
}
