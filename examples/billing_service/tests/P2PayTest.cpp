#include "psps/p2pay/P2PayAmounts.hpp"
#include "psps/p2pay/P2PaySignature.hpp"
#include "psps/p2pay/P2PayStatuses.hpp"
#include "psps/p2pay/P2PayWidget.hpp"

#include <optional>
#include <string>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <gtest/gtest.h>

namespace
{

using billing::psps::p2pay::getAmount;
using billing::psps::p2pay::getDepositRowType;
using billing::psps::p2pay::getSellCurrencyId;
using billing::psps::p2pay::getWidgetLanguage;
using billing::psps::p2pay::getWidgetUrl;
using billing::psps::p2pay::signedByP2Pay;
using billing_api::Currency;
using billing_api::TransactionType;

// A throwaway test key on P-192 (prime192v1, the curve of today's default P2Pay key), made with
//   openssl ecparam -name prime192v1 -genkey -noout -out key.pem && openssl ec -in key.pem -pubout
// and the data signed with `openssl dgst -sha256 -sign key.pem` (DER, then base64). The old code had no
// test of its own (its check was inverted, bug 1).
const std::string publicKey =
  "-----BEGIN PUBLIC KEY-----\n"
  "MEkwEwYHKoZIzj0CAQYIKoZIzj0DAQEDMgAEbw2hOvkrzzpAPHRbjKi/TPo4AZ2t\n"
  "Dw0OsgvWAhoTh7lVmoYdXaidbJbuk8BKma29\n"
  "-----END PUBLIC KEY-----\n";

const std::string data      = R"({"searchRequestId":"0b6f1c3e-5a52-4d2b-9a3e-2f1d6c7b8a90","status":"DONE"})";
const std::string signature = "MDUCGQDazVKeJ6yrsAwEsJU6YHROFHwRhCZ42YgCGF5EAafK0YylcGp7lv/tsW4RefZmAdfIKA==";

billing_api::LanguageCode language(const std::string& code)
{
  const std::optional<billing_api::LanguageCode> made = billing_api::LanguageCode::create(code).value;
  if (!made)
  {
    boxpp::fatal("not a LanguageCode: " + code);
  }

  return *made;
}

TEST(P2PayTest, aSignatureOfTheDataVerifies)
{
  EXPECT_TRUE(signedByP2Pay(data, signature, publicKey));
}

TEST(P2PayTest, changedDataDoesNotVerify)
{
  const std::string changed = R"({"searchRequestId":"0b6f1c3e-5a52-4d2b-9a3e-2f1d6c7b8a90","status":"DONE" })";
  EXPECT_FALSE(signedByP2Pay(changed, signature, publicKey));
}

TEST(P2PayTest, anUnsignedWebhookIsRefused)
{
  // Today any of these passed: the check's result was inverted (bug 1).
  EXPECT_FALSE(signedByP2Pay(data, "", publicKey));
  EXPECT_FALSE(signedByP2Pay(data, "x", publicKey));
  EXPECT_FALSE(signedByP2Pay(data, "not base64!", publicKey));
  EXPECT_FALSE(signedByP2Pay(data, "MAYCAQECAQE=", publicKey)); // a well-formed DER signature (r = s = 1) that doesn't verify
}

TEST(P2PayTest, withoutAKeyNothingVerifies)
{
  EXPECT_FALSE(signedByP2Pay(data, signature, ""));
  EXPECT_FALSE(signedByP2Pay(data, signature, "-----BEGIN PUBLIC KEY-----\nnot a key\n-----END PUBLIC KEY-----\n"));
}

TEST(P2PayTest, statusesMapToTheirRows)
{
  EXPECT_EQ(getDepositRowType("DONE"), TransactionType::DepositWebhookApprovedByPaymentProvider);
  EXPECT_EQ(getDepositRowType("AWAIT_FIAT_SENT"), TransactionType::DepositWebhookAwaitFiatSent);
  EXPECT_EQ(getDepositRowType("AWAIT_FIAT_RECEIVED"), TransactionType::DepositWebhookAwaitFiatReceived);
  EXPECT_EQ(getDepositRowType("DISPUTE"), TransactionType::DepositWebhookDispute);
  EXPECT_EQ(getDepositRowType("CANCELLED"), TransactionType::DepositWebhookDeclinedByPaymentProvider);
  EXPECT_EQ(getDepositRowType("done"), TransactionType::DepositWebhookDeclinedByPaymentProvider);
  // Only P2Pay's spelling: the enum value's own name is not a status.
  EXPECT_EQ(getDepositRowType("Done"), TransactionType::DepositWebhookDeclinedByPaymentProvider);
  EXPECT_EQ(getDepositRowType(""), TransactionType::DepositWebhookDeclinedByPaymentProvider);
}

TEST(P2PayTest, theAmountIsWholeHryvniasRoundedUp)
{
  // The notes' worked example: 10.00 USD at 41.50 = 41500 UAH cents, fee ceil(41500 / 0.92 - 41500) = 3609.
  EXPECT_EQ(getAmount(41500, 3609), 452);
  EXPECT_EQ(getAmount(41500, 0), 415);
}

TEST(P2PayTest, everyCurrencySellsAsUah)
{
  EXPECT_EQ(getSellCurrencyId(Currency::UAH), "2484c217-7a56-477e-b533-1c29e5e04269");
  EXPECT_EQ(getSellCurrencyId(Currency::USD), "2484c217-7a56-477e-b533-1c29e5e04269"); // bug 6, kept
}

TEST(P2PayTest, theWidgetLanguageFallsBackToEnglish)
{
  const std::vector<billing_api::LanguageCode> languages{language("ru"), language("uk"), language("kk"), language("uz"), language("ky")};
  EXPECT_EQ(getWidgetLanguage(languages, language("uk")).value(), "uk");
  EXPECT_EQ(getWidgetLanguage(languages, language("pl")).value(), "en");
  EXPECT_EQ(getWidgetLanguage(languages, std::nullopt).value(), "en");
}

TEST(P2PayTest, theWidgetUrlAppendsTheLanguage)
{
  EXPECT_EQ(getWidgetUrl("https://p2p-widget2.cc/?searchRequestId=abc", language("uk")), "https://p2p-widget2.cc/?searchRequestId=abc&lang=uk");
  EXPECT_EQ(getWidgetUrl("", language("en")), "&lang=en"); // bug 9, kept
}

} // namespace
