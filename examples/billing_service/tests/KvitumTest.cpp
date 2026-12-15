#include "billing/psps/kvitum/KvitumAmounts.hpp"
#include "billing/psps/kvitum/KvitumCurrencies.hpp"
#include "billing/psps/kvitum/KvitumForm.hpp"
#include "billing/psps/kvitum/KvitumPaymentPage.hpp"
#include "billing/psps/kvitum/KvitumSignature.hpp"
#include "billing/psps/kvitum/KvitumStatuses.hpp"
#include "generated/cpp/models/psps/KvitumPaymentPageQueryValidator.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <boxpp/types/Uuid.hpp>
#include <gtest/gtest.h>

namespace
{

using billing::psps::kvitum::callbackFields;
using billing::psps::kvitum::callbackSignature;
using billing::psps::kvitum::callbackSigned;
using billing::psps::kvitum::currencyOfCodeText;
using billing::psps::kvitum::depositRowType;
using billing::psps::kvitum::kvitumCodeOf;
using billing::psps::kvitum::pageAmount;
using billing::psps::kvitum::pageLanguage;
using billing::psps::kvitum::pageSignature;
using billing::psps::kvitum::pageUrl;
using billing::psps::kvitum::paidCents;
using billing_api::Currency;
using billing_api::KvitumCurrencyCode;
using billing_api::TransactionType;

// Test values only (no production key): the old test (KvitumPpTests.cpp) signed with shop 476.
constexpr std::string_view uuid      = "0b6f1c3e-5a52-4d2b-9a3e-2f1d6c7b8a90";
constexpr std::string_view secretKey = "test-secret";
const std::string webhookUrl         = "https://api.example.com/kvitum/deposit_webhook";

// Valid test constants: a refusal is a broken test, so it stops it.
billing_api::LanguageCode language(const std::string& code)
{
  const std::optional<billing_api::LanguageCode> made = billing_api::LanguageCode::create(code).value;
  if (!made)
  {
    boxpp::fatal("not a LanguageCode: " + code);
  }
  return *made;
}

billing_api::Url url(const std::string& text)
{
  const std::optional<billing_api::Url> made = billing_api::Url::create(text).value;
  if (!made)
  {
    boxpp::fatal("not a Url: " + text);
  }
  return *made;
}

boxpp::Uuid uuidOf(std::string_view text)
{
  const std::optional<boxpp::Uuid> made = boxpp::Uuid::create(std::string(text)).value;
  if (!made)
  {
    boxpp::fatal("not a uuid: " + std::string(text));
  }
  return *made;
}

billing_api::PlayerId player(std::uint64_t id)
{
  const std::optional<billing_api::PlayerId> made = billing_api::PlayerId::create(id).value;
  if (!made)
  {
    boxpp::fatal("not a PlayerId");
  }
  return *made;
}

/// A callback as the KvitumPpTests.cpp test built it, plus the fields the signature must skip.
std::map<std::string, std::string> callback()
{
  return {
    {"callback_rejected_url", webhookUrl},
    {"callback_url", webhookUrl},
    {"client_price", "457.0"},
    {"created", "2023-08-28+11:55:09"}, // '+' is a space in the signed text
    {"customer_id", "42"},
    {"description", "null"}, // "null" is skipped
    {"payer_account", ""},   // empty is skipped
    {"payway", "card_uah"},
    {"ps_currency", "980"},
    {"ps_data", "{}"},
    {"shop_amount", "457"},
    {"shop_currency", "980"},
    {"shop_id", "476"},
    {"shop_order_id", std::string(uuid)},
    {"status", "success"},
    {"unknown_field", "ignored"},
  };
}

// sha256 of the values above in field-name order, joined with ':', '+' as a space, then the key:
// python3: hashlib.sha256(("…:2023-08-28 11:55:09:42:card_uah:980:{}:457:980:476:<uuid>:success" + "test-secret").encode())
constexpr std::string_view callbackVector = "acc176cf9b478bac1e48ca7d0cc74afb6bc451a88733a22347b06d7d667206fe";

TEST(KvitumTest, thePageSignatureSignsTheFourMandatoryParameters)
{
  // sha256("457:980:476:<uuid>test-secret")
  const std::optional<std::string> sign = pageSignature(457, KvitumCurrencyCode::UAH, 476, uuid, secretKey);
  ASSERT_TRUE(sign.has_value());
  EXPECT_EQ(*sign, "0771a0c2c28ce0446826d9483a4dabeedbe91d9c297ce40397dc42f5917de40f");
}

TEST(KvitumTest, theCallbackSignatureSignsTheListedNonEmptyFieldsInNameOrder)
{
  const std::optional<std::string> sign = callbackSignature(callback(), secretKey);
  ASSERT_TRUE(sign.has_value());
  EXPECT_EQ(*sign, callbackVector);
}

TEST(KvitumTest, theCallbackSignatureIgnoresSignAndIsTest)
{
  std::map<std::string, std::string> fields = callback();
  fields.insert_or_assign("sign", "anything");
  fields.insert_or_assign("is_test", "true");
  EXPECT_EQ(callbackSignature(fields, secretKey), std::optional<std::string>(callbackVector));
}

TEST(KvitumTest, aCallbackWithNoListedValueHasNoSignature)
{
  // Today this popped from an empty string (bug 7).
  EXPECT_FALSE(callbackSignature({{"sign", "abc"}, {"is_test", "true"}}, secretKey).has_value());
}

TEST(KvitumTest, aCallbackIsSignedWithTheConfiguredKey)
{
  std::map<std::string, std::string> fields = callback();
  fields.insert_or_assign("sign", std::string(callbackVector));
  EXPECT_TRUE(callbackSigned(fields, secretKey, false));
  EXPECT_FALSE(callbackSigned(fields, "another-key", false));
}

TEST(KvitumTest, aCallbackWithoutSignIsRefused)
{
  EXPECT_FALSE(callbackSigned(callback(), secretKey, true));
}

TEST(KvitumTest, isTestIsRefusedUnlessTestModeIsAllowed)
{
  std::map<std::string, std::string> fields = callback();
  fields.insert_or_assign("sign", std::string(callbackVector));
  fields.insert_or_assign("is_test", "true");
  EXPECT_FALSE(callbackSigned(fields, secretKey, false));
  EXPECT_TRUE(callbackSigned(fields, secretKey, true));
}

TEST(KvitumTest, theDummySecretKeyNoLongerSignsATestCallback)
{
  // Today is_test=true was checked against the literal "DummySecretKey" (bug 1).
  std::map<std::string, std::string> fields = callback();
  fields.insert_or_assign("is_test", "true");
  const std::optional<std::string> forged = callbackSignature(fields, "DummySecretKey");
  ASSERT_TRUE(forged.has_value());
  fields.insert_or_assign("sign", *forged);
  EXPECT_FALSE(callbackSigned(fields, secretKey, false));
  EXPECT_FALSE(callbackSigned(fields, secretKey, true));
}

TEST(KvitumTest, theFormIsDecodedWholeThenSplit)
{
  // Today's split_query(uri::decode(body)): an encoded '&' or '=' splits (bug 6), '+' stays.
  const std::map<std::string, std::string> fields = callbackFields("a=1%262&b=x%3Dy&c=d+e&=empty-key&flag");
  const std::map<std::string, std::string> expected{
    {"", "empty-key"},
    {"a", "1"},
    {"b", "x=y"},
    {"c", "d+e"},
  };
  EXPECT_EQ(fields, expected);
}

TEST(KvitumTest, aRepeatedFieldKeepsItsLastValue)
{
  EXPECT_EQ(callbackFields("status=fail&status=success"), (std::map<std::string, std::string>{{"status", "success"}}));
}

TEST(KvitumTest, semicolonsSplitOnlyWhereNoAmpersandFollows)
{
  const std::map<std::string, std::string> expected{
    {"a", "1"},
    {"b", "2;c=3"},
    {"d", "4"},
    {"e", "5"},
  };
  EXPECT_EQ(callbackFields("a=1&b=2;c=3&d=4;e=5"), expected);
}

TEST(KvitumTest, anEmptyBodyHasNoFields)
{
  EXPECT_TRUE(callbackFields("").empty());
}

TEST(KvitumTest, onlySuccessApproves)
{
  EXPECT_EQ(depositRowType("success"), TransactionType::DepositWebhookApprovedByPaymentProvider);
  EXPECT_EQ(depositRowType("fail"), TransactionType::DepositWebhookDeclinedByPaymentProvider);
  EXPECT_EQ(depositRowType("SUCCESS"), TransactionType::DepositWebhookDeclinedByPaymentProvider);
  EXPECT_EQ(depositRowType("Success"), TransactionType::DepositWebhookDeclinedByPaymentProvider);
  EXPECT_EQ(depositRowType(""), TransactionType::DepositWebhookDeclinedByPaymentProvider);
}

TEST(KvitumTest, currenciesAreTheirIsoNumericCodes)
{
  EXPECT_EQ(kvitumCodeOf(Currency::UAH), KvitumCurrencyCode::UAH);
  EXPECT_EQ(kvitumCodeOf(Currency::USD), KvitumCurrencyCode::USD);
  EXPECT_EQ(kvitumCodeOf(Currency::EUR), KvitumCurrencyCode::EUR);
  EXPECT_FALSE(kvitumCodeOf(Currency::BRL).has_value());
  EXPECT_EQ(currencyOfCodeText("980"), Currency::UAH);
  EXPECT_EQ(currencyOfCodeText("840"), Currency::USD);
  EXPECT_EQ(currencyOfCodeText("978"), Currency::EUR);
  EXPECT_FALSE(currencyOfCodeText("986").has_value());
  EXPECT_FALSE(currencyOfCodeText("").has_value());
  EXPECT_FALSE(currencyOfCodeText("980 ").has_value());
  EXPECT_FALSE(currencyOfCodeText("UAH").has_value());
}

TEST(KvitumTest, thePageAmountIsWholeHryvniasRoundedUp)
{
  // The notes' worked example: 10.00 USD at 41.50 = 41500 UAH cents, fee ceil(41500 / 0.91 - 41500) = 4105.
  EXPECT_EQ(pageAmount(41500, 4105), 457);
  EXPECT_EQ(pageAmount(41500, 0), 415);
  EXPECT_EQ(pageAmount(90000, 1), 901);
}

TEST(KvitumTest, thePaidAmountIsReadAsTodayLexicalCastReadsIt)
{
  EXPECT_EQ(paidCents("457.0"), std::optional<std::int64_t>(45700));
  EXPECT_EQ(paidCents("332"), std::optional<std::int64_t>(33200));
  EXPECT_EQ(paidCents("456.29"), std::optional<std::int64_t>(45629));
  // 1.15 * 100 is 114.99999999999999 in a double: today's lexical_cast throws (bug 3).
  EXPECT_FALSE(paidCents("1.15").has_value());
  EXPECT_FALSE(paidCents("").has_value());
  EXPECT_FALSE(paidCents("12,5").has_value());
  EXPECT_FALSE(paidCents("abc").has_value());
}

TEST(KvitumTest, thePageLanguageFallsBackToUkrainian)
{
  const std::vector<billing_api::LanguageCode> languages{language("uk"), language("en"), language("pl")};
  EXPECT_EQ(pageLanguage(languages, language("en")).value(), "en");
  EXPECT_EQ(pageLanguage(languages, language("ru")).value(), "uk");
  EXPECT_EQ(pageLanguage(languages, std::nullopt).value(), "uk");
  const std::vector<billing_api::LanguageCode> withUa{language("ua"), language("en")};
  EXPECT_EQ(pageLanguage(withUa, language("ua")).value(), "uk");
}

TEST(KvitumTest, thePageUrlKeepsTodaysOrderUnencoded)
{
  const boxpp::CreateResult<KvitumPaymentPageQuery> query = KvitumPaymentPageQueryValidator::create(KvitumPaymentPageQuery::Fields{
    .lang                  = language("uk"),
    .amount                = 457,
    .currency              = KvitumCurrencyCode::UAH,
    .shop_id               = 476,
    .sign                  = "0771a0c2c28ce0446826d9483a4dabeedbe91d9c297ce40397dc42f5917de40f",
    .shop_order_id         = uuidOf(uuid),
    .failed_url            = url("https://example.com/depositfail"),
    .success_url           = url("https://example.com/depositsuccess"),
    .customer_id           = player(42),
    .callback_url          = url(webhookUrl),
    .callback_rejected_url = url(webhookUrl),
  });
  ASSERT_NE(query.model, nullptr) << query.error.value_or("");
  EXPECT_EQ(pageUrl(url("https://pay.kvitum.net"), *query.model),
            "https://pay.kvitum.net/uk/pay?amount=457&currency=980&shop_id=476"
            "&sign=0771a0c2c28ce0446826d9483a4dabeedbe91d9c297ce40397dc42f5917de40f"
            "&shop_order_id=0b6f1c3e-5a52-4d2b-9a3e-2f1d6c7b8a90&failed_url=https://example.com/depositfail"
            "&success_url=https://example.com/depositsuccess&customer_id=42"
            "&callback_url=https://api.example.com/kvitum/deposit_webhook"
            "&callback_rejected_url=https://api.example.com/kvitum/deposit_webhook");
}

} // namespace
