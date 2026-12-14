#include "billing/providers/payplace/PayplaceAmounts.hpp"
#include "billing/providers/payplace/PayplaceCardMasks.hpp"
#include "billing/providers/payplace/PayplaceCodes.hpp"
#include "billing/providers/payplace/PayplacePaymentAccounts.hpp"
#include "billing/providers/payplace/PayplacePurposeText.hpp"
#include "billing/providers/payplace/PayplaceSignature.hpp"
#include "billing/providers/payplace/PayplaceVariants.hpp"

#include <optional>
#include <string>

#include <gtest/gtest.h>

namespace
{

using billing_api::PaymentResolution;
using billing_api::PayplaceFailureReason;
using billing_api::PayplacePaymentNetwork;
using billing_api::PayplaceResolution;
using billing_api::PayplaceService;
using billing_api::PayplaceTrxStatus;
namespace payplace = billing::providers::payplace;

// Today's golden test's callback (api/tests/src/tests/PayplacePpTests.cpp:12-24), exactly these bytes, signed with
// a made-up key (today's test uses Payplace's sandbox key, which is a credential and stays out of this
// repository); the algorithm reproduces today's vector with that key.
const std::string vectorBody =
  R"json({"data":{"type":"payout-invoices","id":"cpoi_8k7e3O90zQ4Q5KVx","attributes":{"status":"terminated","resolution":"ok","amount":200,"payout_amount":200,"currency":"UAH","service_currency":"UAH","service_amount":200,"service_payout_amount":200,"reference_id":"a5c22bfb-04c1-4dbf-8b46-9753bf1f6570abc","test_mode":true,"description":null,"fee":0,"writeoff":200,"exchange_rate":1,"failed":1768744828,"processed":null,"processed_amount":null,"processed_fee":null,"processed_writeoff":null,"metadata":{"tax":"1234567900","purpose":"\u041f\u043e\u0432\u0435\u0440\u043d\u0435\u043d\u043d\u044f \u043a\u043e\u0448\u0442\u0456\u0432, \u0432\u043d\u0435\u0441\u0435\u043d\u0438\u0445 \u0433\u0440\u0430\u0432\u0446\u044f\u043c\u0438 \u0434\u043b\u044f \u0443\u0447\u0430\u0441\u0442\u0456 \u0432 \u0430\u0437\u0430\u0440\u0442\u043d\u0438\u0445 \u0456\u0433\u0440\u0430\u0445"},"created":1768744678,"updated":1768744828,"fields":{"card_number":"512381******0000"},"callback_url":"https:\/\/webhook.site\/b5e5852e-e4fb-43e8-886a-9c9bd388883e","source":"merchant_api","context":{"card":{"reference_id":"cdd05136f4ead4689c5a871f42e7ae0d9517104a55033ddd7ebaf475fd8540b6"}},"callback_logs":[],"moderation_required":false,"payload":{"payment_card":{"network":"mastercard","issuer_name":"FIRST DATA CORPORATION","issuer_country":"US"}},"failure_reason":null,"payouts":[]},"relationships":{"payout-service":{"data":{"type":"payout-services","id":"payment_card_uah"}},"payout-method":{"data":{"type":"payout-methods","id":"payment_card"}},"customer":{"data":{"type":"customers","id":"cus_G4mxlBeTkviL8cpN"}}},"links":{"self":"\/api\/payout-invoices\/cpoi_8k7e3O90zQ4Q5KVx"}},"included":[{"type":"customers","id":"cus_G4mxlBeTkviL8cpN","attributes":{"reference_id":"120351565","email":"somename@domain.com","name":"Alex The Great","phone":null,"description":null,"created":1768744678,"metadata":[],"avatar":"https:\/\/www.gravatar.com\/avatar\/4622f1538d10550c9929fb71993b29bc?s=20&d=mm&r=g","archived":false,"processing_options":{"payment_enabled":true,"payout_enabled":true},"address":{"street":null,"country":null,"region":null,"city":null,"full_address":null,"post_code":null},"date_of_birth":null,"individual_tax_id":null,"passport_number":null,"passport_series":null,"first_name":null,"surname":null,"patronymic":null},"relationships":{"commerce-account":{"data":{"type":"commerce-accounts","id":"coma_RE9iNMaWoaNXG7P0"}}}}]})json";
const std::string vectorKey       = "sk_test_billing_port_made_up_key_0000000000000000000";
const std::string vectorSignature = "yNt2Qj0WzBYHrwbGlaxDQYxpOUw=";

TEST(PayplaceSignatureTest, TodaysCallback)
{
  EXPECT_EQ(payplace::signatureOf(vectorKey, vectorBody), std::optional<std::string>(vectorSignature));
  EXPECT_TRUE(payplace::signatureMatches(vectorSignature, vectorKey, vectorBody));
}

TEST(PayplaceSignatureTest, KeyBodyKey)
{
  // base64(SHA1("k" + "{\"a\":1}" + "k")), computed apart.
  EXPECT_EQ(payplace::signatureOf("k", R"({"a":1})"), std::optional<std::string>("nYK7j8yDMUrrDLPrCyRsEzp7HOg="));
}

TEST(PayplaceSignatureTest, ByteExactAndCaseSensitive)
{
  std::string changed = vectorBody;
  changed.push_back(' ');
  EXPECT_FALSE(payplace::signatureMatches(vectorSignature, vectorKey, changed));
  EXPECT_FALSE(payplace::signatureMatches("YNt2Qj0WzBYHrwbGlaxDQYxpOUw=", vectorKey, vectorBody));
  EXPECT_FALSE(payplace::signatureMatches(vectorSignature, "another key", vectorBody));
  EXPECT_FALSE(payplace::signatureMatches("", vectorKey, vectorBody));
}

TEST(PayplaceCodesTest, StatusesByTheirWireStrings)
{
  EXPECT_EQ(payplace::statusOf(std::string("processed")), PayplaceTrxStatus::Processed);
  EXPECT_EQ(payplace::statusOf(std::string("process_failed")), PayplaceTrxStatus::ProcessFailed);
  EXPECT_EQ(payplace::statusOf(std::string("authorize_pending")), PayplaceTrxStatus::AuthorizePending);
  EXPECT_EQ(payplace::statusOf(std::string("authorized")), PayplaceTrxStatus::Authorized);
  EXPECT_EQ(payplace::statusOf(std::string("voided")), PayplaceTrxStatus::Voided);
  EXPECT_EQ(payplace::statusOf(std::string("partially_refunded")), PayplaceTrxStatus::PartiallyRefunded);
  EXPECT_EQ(payplace::statusOf(std::string("Processed")), PayplaceTrxStatus::Invalid);
  EXPECT_EQ(payplace::statusOf(std::string("")), PayplaceTrxStatus::Invalid);
  EXPECT_EQ(payplace::statusOf(std::nullopt), PayplaceTrxStatus::Invalid);
}

TEST(PayplaceCodesTest, TerminatedAndPartiallyProcessedStayUnknownAsToday)
{
  // Bug B3, kept: today's string maps don't have them.
  EXPECT_EQ(payplace::statusOf(std::string("terminated")), PayplaceTrxStatus::Invalid);
  EXPECT_EQ(payplace::statusOf(std::string("partially_processed")), PayplaceTrxStatus::Invalid);
}

TEST(PayplaceCodesTest, ResolutionsMapAsToday)
{
  EXPECT_EQ(payplace::resolutionOf(std::string("ok")), PayplaceResolution::Ok);
  EXPECT_EQ(payplace::resolutionOf(std::string("ACCESS_DENIED")), PayplaceResolution::AccessDenied);
  EXPECT_EQ(payplace::resolutionOf(std::string("access_denied")), PayplaceResolution::Invalid);
  EXPECT_EQ(payplace::resolutionOf(std::string("expired")), PayplaceResolution::Expired);
  EXPECT_EQ(payplace::resolutionOf(std::nullopt), PayplaceResolution::Invalid);

  EXPECT_EQ(payplace::paymentResolutionOf(PayplaceResolution::Ok), PaymentResolution::Ok);
  EXPECT_EQ(payplace::paymentResolutionOf(PayplaceResolution::AntifraudError), PaymentResolution::DeclinedError);
  EXPECT_EQ(payplace::paymentResolutionOf(PayplaceResolution::BlockedByFirewall), PaymentResolution::DeclinedError);
  EXPECT_EQ(payplace::paymentResolutionOf(PayplaceResolution::CustomerIsBlocked), PaymentResolution::InvalidAccount);
  EXPECT_EQ(payplace::paymentResolutionOf(PayplaceResolution::DuplicatedTransaction), PaymentResolution::InvalidRequest);
  EXPECT_EQ(payplace::paymentResolutionOf(PayplaceResolution::GeneralFatalError), PaymentResolution::ProcessFailed);
  EXPECT_EQ(payplace::paymentResolutionOf(PayplaceResolution::Error), PaymentResolution::ProcessFailed);
  EXPECT_EQ(payplace::paymentResolutionOf(PayplaceResolution::Auth3dsRequired), PaymentResolution::CardVerificationFailed);
  EXPECT_EQ(payplace::paymentResolutionOf(PayplaceResolution::CardBlockedByInvalidPin), PaymentResolution::PinTriesLimitWasReached);
  EXPECT_EQ(payplace::paymentResolutionOf(PayplaceResolution::AuthFatalError), PaymentResolution::AuthorizeFailed);
  EXPECT_EQ(payplace::paymentResolutionOf(PayplaceResolution::InvalidToken), PaymentResolution::InvalidCredentials);
  EXPECT_EQ(payplace::paymentResolutionOf(PayplaceResolution::FatalTimeout), PaymentResolution::Timeout);
  EXPECT_EQ(payplace::paymentResolutionOf(PayplaceResolution::InvalidExpireDate), PaymentResolution::InvalidExpireDate);

  EXPECT_EQ(payplace::storedResolutionOf(std::string("insufficient_funds")), std::optional<PaymentResolution>(PaymentResolution::InsufficientFunds));
  EXPECT_FALSE(payplace::storedResolutionOf(std::string("something new")).has_value());
  EXPECT_FALSE(payplace::storedResolutionOf(std::string("invalid")).has_value());
}

TEST(PayplaceCodesTest, FailureReasonsAreLenient)
{
  EXPECT_EQ(payplace::failureReasonOf(std::nullopt), PayplaceFailureReason::Invalid);
  EXPECT_EQ(payplace::failureReasonOf(std::string("")), PayplaceFailureReason::Invalid);
  EXPECT_EQ(payplace::failureReasonOf(std::string("invalid")), PayplaceFailureReason::Invalid);
  EXPECT_EQ(payplace::failureReasonOf(std::string("foreign_card")), PayplaceFailureReason::ForeignCard);
  EXPECT_EQ(payplace::failureReasonOf(std::string("visa_blocked")), PayplaceFailureReason::VisaBlocked);
  EXPECT_EQ(payplace::failureReasonOf(std::string("unknown")), PayplaceFailureReason::Unknown);
  EXPECT_EQ(payplace::failureReasonOf(std::string("brand new reason")), PayplaceFailureReason::Unknown);
}

TEST(PayplaceCodesTest, ServicesAndNetworks)
{
  EXPECT_EQ(payplace::serviceOf("mtb_uah_invoice"), PayplaceService::MtbUahInvoice);
  EXPECT_EQ(payplace::serviceOf("payment_card_uah_hpp"), PayplaceService::PaymentCardUahHpp);
  EXPECT_EQ(payplace::serviceOf("applepay_uah_hpp"), PayplaceService::ApplePayUahHpp);
  EXPECT_EQ(payplace::serviceOf("mtb_uah"), PayplaceService::MtbUahPayout);
  EXPECT_EQ(payplace::serviceOf("MtbUahPayout"), PayplaceService::Invalid);
  EXPECT_EQ(payplace::networkOf(std::string("MasterCard")), PayplacePaymentNetwork::Mastercard);
  EXPECT_EQ(payplace::networkOf(std::string("visa")), PayplacePaymentNetwork::Visa);
  EXPECT_EQ(payplace::networkOf(std::string("prostir")), PayplacePaymentNetwork::Unknown);
  EXPECT_EQ(payplace::networkOf(std::nullopt), PayplacePaymentNetwork::Unknown);
}

TEST(PayplaceVariantsTest, ServicesAndKeys)
{
  EXPECT_EQ(payplace::payinServiceOf(billing_api::PspId::PayplaceIban, std::nullopt), PayplaceService::MtbUahInvoice);
  EXPECT_EQ(payplace::payinServiceOf(billing_api::PspId::PayplaceCard, std::nullopt), PayplaceService::PaymentCardUahHpp);
  EXPECT_EQ(payplace::payinServiceOf(billing_api::PspId::PayplaceAppleGooglePay, std::string("ios")), PayplaceService::ApplePayUahHpp);
  EXPECT_EQ(payplace::payinServiceOf(billing_api::PspId::PayplaceAppleGooglePay, std::string("apple computer, inc.")), PayplaceService::ApplePayUahHpp);
  EXPECT_EQ(payplace::payinServiceOf(billing_api::PspId::PayplaceAppleGooglePay, std::string("IOS")), PayplaceService::GooglePayUahHpp);
  EXPECT_EQ(payplace::payinServiceOf(billing_api::PspId::PayplaceAppleGooglePay, std::nullopt), PayplaceService::GooglePayUahHpp);
  EXPECT_EQ(payplace::payoutServiceOf(billing_api::PspId::PayplaceIban), PayplaceService::MtbUahPayout);
  EXPECT_EQ(payplace::payoutServiceOf(billing_api::PspId::PayplaceCard), PayplaceService::PaymentCardUah);
  EXPECT_EQ(payplace::depositProviderOf(PayplaceService::GooglePayUahHpp), std::optional(billing_api::PspId::PayplaceAppleGooglePay));
  EXPECT_FALSE(payplace::depositProviderOf(PayplaceService::PaymentCardUah).has_value());
  EXPECT_EQ(payplace::withdrawalProviderOf(PayplaceService::MtbUahPayout), std::optional(billing_api::PspId::PayplaceIban));
  EXPECT_FALSE(payplace::withdrawalProviderOf(PayplaceService::MtbUahInvoice).has_value());
}

TEST(PayplaceAmountsTest, RequestsAreTwoDecimalStrings)
{
  EXPECT_EQ(payplace::amountText(123450), "1234.50");
  EXPECT_EQ(payplace::amountText(85000), "850.00");
  EXPECT_EQ(payplace::amountText(1), "0.01");
  EXPECT_EQ(payplace::amountText(0), "0.00");
}

TEST(PayplaceAmountsTest, AnswersLoseTheirFractionAsToday)
{
  // Bug B2, kept: the number is read as an int64 before × 100.
  EXPECT_EQ(payplace::wholeMajorCents(1234.5), std::optional<std::int64_t>(123400));
  EXPECT_EQ(payplace::wholeMajorCents(200.0), std::optional<std::int64_t>(20000));
  EXPECT_EQ(payplace::wholeMajorCents(0.99), std::optional<std::int64_t>(0));
  EXPECT_FALSE(payplace::wholeMajorCents(1e300).has_value());
}

TEST(PayplaceAmountsTest, PayoutPartsAreDecimalText)
{
  EXPECT_EQ(payplace::centsOfDecimalText("850.00"), std::optional<std::int64_t>(85000));
  EXPECT_EQ(payplace::centsOfDecimalText("850.5"), std::optional<std::int64_t>(85050));
  EXPECT_EQ(payplace::centsOfDecimalText("850.129"), std::optional<std::int64_t>(85012));
  EXPECT_EQ(payplace::centsOfDecimalText("850"), std::optional<std::int64_t>(85000));
  EXPECT_EQ(payplace::centsOfDecimalText(".5"), std::optional<std::int64_t>(50));
  EXPECT_EQ(payplace::centsOfDecimalText(""), std::optional<std::int64_t>(0));
  EXPECT_FALSE(payplace::centsOfDecimalText("8,50").has_value());
  EXPECT_FALSE(payplace::centsOfDecimalText("-1.00").has_value());
}

TEST(PayplaceCardMasksTest, MasksAsToday)
{
  EXPECT_EQ(payplace::normalizedCardMask("512381******0000"), "512381+0000");
  EXPECT_EQ(payplace::normalizedCardMask("51238112****0000"), "512381+0000");
  EXPECT_EQ(payplace::normalizedCardMask("5123**0000"), "5123+0000");
  EXPECT_EQ(payplace::maskPrefix("512381+0000"), "512381");
  EXPECT_EQ(payplace::maskSuffix("512381+0000"), "0000");
  EXPECT_TRUE(payplace::cardMaskMatches("512381+0000", "512381", "0000"));
  EXPECT_FALSE(payplace::cardMaskMatches("512381+0001", "512381", "0000"));
  EXPECT_FALSE(payplace::cardMaskMatches("512381******0000", "512381", "0000"));
  EXPECT_FALSE(payplace::cardMaskMatches("5123810000", "512381", "0000"));
  EXPECT_TRUE(payplace::cardMaskMatchesCardNumber("512381+0000", "5123810000000000"));
  EXPECT_EQ(payplace::maskedIban("UA21 3223 1300 0002 6007 2335 6600 1"), "UA213223+6001");
  EXPECT_EQ(payplace::maskedIban("UA12"), "UA12");
}

TEST(PayplaceCardMasksTest, NoFullCardNumberIsStored)
{
  EXPECT_EQ(payplace::maskedCardNumber("5123810000001234"), "512381******1234");
  EXPECT_EQ(payplace::cardAccountOf("5123810000001234"), "512381+1234");
  EXPECT_EQ(payplace::cardAccountOf("512381******1234"), "512381+1234");
}

TEST(PayplacePurposeTextTest, PayerInThePurpose)
{
  const std::string purpose = "Платник Іваненко Іван Іванович ІПН 1234567890 / рахунок UA213223130000026007233566001 поповнення";
  EXPECT_EQ(payplace::ibanInPurpose(purpose), "UA213223130000026007233566001");
  EXPECT_EQ(payplace::taxIdInPurpose(purpose), "1234567890");
  EXPECT_EQ(payplace::fullNameInPurpose(purpose, ""), "Іваненко Іван Іванович");
  EXPECT_EQ(payplace::fullNameInPurpose("Петренко Петро / поповнення", ""), "Петренко Петро");
  EXPECT_EQ(payplace::fullNameInPurpose("поповнення від Петренко Петро", "Петренко Петро"), "Петренко Петро");
  EXPECT_EQ(payplace::fullNameInPurpose("поповнення", "Петренко Петро"), "");
  EXPECT_EQ(payplace::taxIdInPurpose("12345678901 1234"), "");
  EXPECT_EQ(payplace::ibanInPurpose("UA12345"), "");
  EXPECT_TRUE(payplace::isUkrainianIban("UA213223130000026007233566001"));
  EXPECT_FALSE(payplace::isUkrainianIban("UA2132231300 00026007233566001"));
  EXPECT_FALSE(payplace::isUkrainianIban("UA1234"));
}

} // namespace
