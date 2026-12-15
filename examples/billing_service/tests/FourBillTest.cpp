#include "billing/core/ExpectValid.hpp"
#include "billing/providers/fourbill/FourBillAmounts.hpp"
#include "billing/providers/fourbill/FourBillAuthentication.hpp"
#include "billing/providers/fourbill/FourBillRefusals.hpp"
#include "billing/providers/fourbill/FourBillRequests.hpp"
#include "billing/providers/fourbill/FourBillStatusMapping.hpp"
#include "billing/providers/fourbill/FourBillWireNames.hpp"
#include "generated/cpp/models/providers/FourBillErrorValidator.hpp"
#include "generated/cpp/models/providers/FourBillMethodSettingsValidator.hpp"
#include "generated/cpp/models/storage/PaymentProviderDataValidator.hpp"

#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace
{

using billing::providers::fourbill::authHash;
using billing::providers::fourbill::authOf;
using billing::providers::fourbill::depositCredit;
using billing::providers::fourbill::depositFee;
using billing::providers::fourbill::depositRowType;
using billing::providers::fourbill::depositTotal;
using billing::providers::fourbill::isRefusal;
using billing::providers::fourbill::localeFor;
using billing::providers::fourbill::payeeName;
using billing::providers::fourbill::payoutFee;
using billing::providers::fourbill::payoutFields;
using billing::providers::fourbill::payoutTotal;
using billing::providers::fourbill::statusOf;
using billing::providers::fourbill::withdrawalRowType;
using billing::providers::fourbill::withUuid;
using billing_api::FourBillStatus;
using billing_api::TransactionType;

// Test values only: no production secret. 4bill's old code has no tests (docs/source-notes/fourbill.md), so
// the vectors are MD5 of point + secret + key computed outside (`printf '%s' 12345s3cr3t1700000000 | md5`).

// Valid test constants: a refusal is a broken test, so it stops it.
template<typename Strong, typename Value>
Strong strong(Value value)
{
  const std::optional<Strong> made = Strong::create(value).value;
  if (!made)
  {
    boxpp::fatal("a test constant is refused");
  }
  return *made;
}

// A provider row with today's 4bill fees: Pix 0.03 / 0.03, Mercado Pago 0.07 / 0.035, no fixed fee.
PaymentProviderData provider(billing_api::PspId id, billing_api::Currency currency, double depositRatio, double withdrawalRatio)
{
  return billing::expectValid(PaymentProviderDataValidator::create(PaymentProviderData::Fields{
                                .id                    = id,
                                .name                  = strong<billing_api::PspName>(std::string("FourBill")),
                                .currency_id           = currency,
                                .deposit_fee_ratio     = strong<billing_api::PspFeeRatio>(depositRatio),
                                .deposit_fee_cents     = strong<billing_api::CentsOrZero>(std::int64_t{0}),
                                .withdrawal_fee_ratio  = strong<billing_api::PspFeeRatio>(withdrawalRatio),
                                .withdrawal_fee_cents  = strong<billing_api::CentsOrZero>(std::int64_t{0}),
                                .logo_url              = std::nullopt,
                                .exposure_rule_applies = false,
                                .active                = true,
                                .created_at            = std::chrono::system_clock::time_point{},
                                .updated_at            = std::chrono::system_clock::time_point{},
                                .archived_at           = std::nullopt,
                              }),
                              "PaymentProviderData");
}

PaymentProviderData pix()
{
  return provider(billing_api::PspId::FourBillPix, billing_api::Currency::BRL, 0.03, 0.03);
}

PaymentProviderData mercadoPago()
{
  return provider(billing_api::PspId::FourBillMercadoPago, billing_api::Currency::ARS, 0.07, 0.035);
}

// --- the auth object ------------------------------------------------------------------------------------

TEST(FourBillTest, AuthHashIsLowerHexMd5OfPointSecretAndKey)
{
  EXPECT_EQ(authHash(12345, "s3cr3t", 1700000000), billing_api::Md5Hash::create(std::string("94b838d0584962da468f0a55781a332d")).value);
  EXPECT_EQ(authHash(70, "secret_key_example", 1734186000), billing_api::Md5Hash::create(std::string("e4098f7ae80da78433892459d649409e")).value);
}

TEST(FourBillTest, AuthObjectCarriesTheKeyThePointAndTheHash)
{
  const FourBillMethodSettings method    = billing::expectValid(FourBillMethodSettingsValidator::create(FourBillMethodSettings::Fields{
                                                                  .secret_key        = "s3cr3t",
                                                                  .payin_service_id  = 1,
                                                                  .payout_service_id = 2,
                                                                  .point_id          = 12345,
                                                                  .wallet_id         = 3,
                                                             }),
                                                             "FourBillMethodSettings");
  const std::optional<FourBillAuth> auth = authOf(method, 1700000000);
  ASSERT_TRUE(auth.has_value());
  EXPECT_EQ(auth->key(), 1700000000U);
  EXPECT_EQ(auth->point(), 12345U);
  EXPECT_EQ(auth->hash(), "94b838d0584962da468f0a55781a332d");
}

// --- statuses -------------------------------------------------------------------------------------------

TEST(FourBillTest, StatusNumbersAreTodaysTable)
{
  EXPECT_EQ(statusOf(0), std::optional<FourBillStatus>(FourBillStatus::New));
  EXPECT_EQ(statusOf(1), std::optional<FourBillStatus>(FourBillStatus::Success));
  EXPECT_EQ(statusOf(2), std::optional<FourBillStatus>(FourBillStatus::Failed));
  EXPECT_EQ(statusOf(3), std::optional<FourBillStatus>(FourBillStatus::Cancelled));
  EXPECT_EQ(statusOf(4), std::optional<FourBillStatus>(FourBillStatus::Reversed));
  EXPECT_EQ(statusOf(5), std::optional<FourBillStatus>(FourBillStatus::Expired));
  EXPECT_EQ(statusOf(6), std::optional<FourBillStatus>(FourBillStatus::Authorized));
  EXPECT_EQ(statusOf(10), std::optional<FourBillStatus>(FourBillStatus::Pending));
  EXPECT_FALSE(statusOf(-1).has_value());
  EXPECT_FALSE(statusOf(7).has_value());
  EXPECT_FALSE(statusOf(256 + 1).has_value());
}

TEST(FourBillTest, DepositStatusesWriteTodaysRows)
{
  EXPECT_EQ(depositRowType(1).value, std::optional<TransactionType>(TransactionType::DepositWebhookApprovedByPaymentProvider));
  EXPECT_EQ(depositRowType(2).value, std::optional<TransactionType>(TransactionType::DepositRequestedByPlayerFailed));
  EXPECT_EQ(depositRowType(3).value, std::optional<TransactionType>(TransactionType::DepositWebhookDeclinedByPaymentProvider));
  EXPECT_EQ(depositRowType(10).value, std::optional<TransactionType>(TransactionType::DepositWebhookAwaitFiatReceived));
  EXPECT_EQ(depositRowType(5).value, std::optional<TransactionType>(TransactionType::DepositLinkExpired));
}

TEST(FourBillTest, UnhandledDepositStatusesAreIncorrectWebhookStatus)
{
  for (const std::int64_t code : std::vector<std::int64_t>{0, 4, 6, 7, -1})
  {
    const billing::Outcome<TransactionType> refused = depositRowType(code);
    ASSERT_FALSE(refused.ok()) << code;
    ASSERT_TRUE(refused.failure.has_value());
    EXPECT_EQ(refused.failure->kind(), billing_api::BillingFailureKind::BadRequest);
    EXPECT_EQ(refused.failure->code(), std::optional<std::string>("IncorrectDepositWebhookStatus"));
  }
  const billing::Outcome<TransactionType> invalid = depositRowType(-1);
  ASSERT_TRUE(invalid.failure.has_value());
  EXPECT_EQ(invalid.failure->description(), "Failed to determine payment status - payment status is invalid or empty.");
  const billing::Outcome<TransactionType> reversed = depositRowType(4);
  ASSERT_TRUE(reversed.failure.has_value());
  EXPECT_EQ(reversed.failure->description(), "Failed to determine payment status. Received status code: ");
}

TEST(FourBillTest, PayoutStatusesWriteTodaysRows)
{
  EXPECT_EQ(withdrawalRowType(1).value, std::optional<TransactionType>(TransactionType::WithdrawalWebhookApprovedByPaymentProvider));
  EXPECT_EQ(withdrawalRowType(2).value, std::optional<TransactionType>(TransactionType::WithdrawalWebhookDeclinedByPaymentProvider));
  EXPECT_EQ(withdrawalRowType(3).value, std::optional<TransactionType>(TransactionType::WithdrawalWebhookDeclinedByPaymentProvider));
  EXPECT_EQ(withdrawalRowType(10).value, std::optional<TransactionType>(TransactionType::WithdrawalWebhookQueuedByPaymentProvider));
  // Bug 4, kept: an expired payout is a deposit's DepositLinkExpired.
  EXPECT_EQ(withdrawalRowType(5).value, std::optional<TransactionType>(TransactionType::DepositLinkExpired));
  for (const std::int64_t code : std::vector<std::int64_t>{0, 4, 6, 99})
  {
    const billing::Outcome<TransactionType> refused = withdrawalRowType(code);
    ASSERT_TRUE(refused.failure.has_value()) << code;
    EXPECT_EQ(refused.failure->code(), std::optional<std::string>("IncorrectWithdrawalWebhookStatus"));
  }
}

// --- amounts --------------------------------------------------------------------------------------------

TEST(FourBillTest, DepositGrossesUpTheFeeAndRoundsUp)
{
  // 10000 / 0.97 − 10000 = 309.28 → 310; 10000 / 0.93 − 10000 = 752.69 → 753.
  EXPECT_EQ(depositFee(pix(), 10000), 310);
  EXPECT_EQ(depositTotal(10000, 310), std::optional<std::int64_t>(10310));
  EXPECT_EQ(depositFee(mercadoPago(), 10000), 753);
  EXPECT_EQ(depositFee(pix(), 0), 0);
}

TEST(FourBillTest, PayoutFeeIsTheDepositFeeAsToday)
{
  // Bug 1, kept: Mercado Pago's 0.035 withdrawal ratio is ignored, the deposit's 0.07 grossed up is taken.
  EXPECT_EQ(payoutFee(mercadoPago(), 10000), 753);
  EXPECT_EQ(payoutTotal(10000, 753), std::optional<std::int64_t>(9247));
  EXPECT_EQ(payoutFee(pix(), 10000), 310);
  EXPECT_EQ(payoutTotal(10000, 310), std::optional<std::int64_t>(9690));
}

TEST(FourBillTest, DepositCreditIsPaidLessFee)
{
  EXPECT_EQ(depositCredit(2000, 62), std::optional<std::int64_t>(1938));
  EXPECT_EQ(depositCredit(0, 62), std::optional<std::int64_t>(-62));
  EXPECT_FALSE(depositCredit(std::numeric_limits<std::int64_t>::min(), 1).has_value());
  EXPECT_FALSE(depositTotal(std::numeric_limits<std::int64_t>::max(), 1).has_value());
}

// --- requests -------------------------------------------------------------------------------------------

TEST(FourBillTest, WebhookUrlTakesTheUuid)
{
  EXPECT_EQ(withUuid("https://api.example.com/fourbill/deposit_webhook/%1%", "0b6f1c3e-5a52-4d2b-9a3e-2f1d6c7b8a90"),
            "https://api.example.com/fourbill/deposit_webhook/0b6f1c3e-5a52-4d2b-9a3e-2f1d6c7b8a90");
  EXPECT_EQ(withUuid("https://api.example.com/hook", "x"), "https://api.example.com/hook");
}

TEST(FourBillTest, LocaleIsThePlayersWhenThePageHasIt)
{
  const std::vector<billing_api::LanguageCode> available{
    strong<billing_api::LanguageCode>(std::string("en")),
    strong<billing_api::LanguageCode>(std::string("pt")),
  };
  EXPECT_EQ(localeFor(strong<billing_api::LanguageCode>(std::string("pt")), available), "pt");
  EXPECT_EQ(localeFor(strong<billing_api::LanguageCode>(std::string("es")), available), "en");
  EXPECT_EQ(localeFor(std::nullopt, available), "en");
}

TEST(FourBillTest, CardHolderNameSplitsAtTheFirstSpace)
{
  const std::optional<FourBillPayeeName> name = payeeName("Maria de la Cruz");
  ASSERT_TRUE(name.has_value());
  EXPECT_EQ(name->first_name(), "Maria");
  EXPECT_EQ(name->last_name(), "de la Cruz");
  EXPECT_FALSE(payeeName("Maria").has_value());
}

TEST(FourBillTest, PixPayoutSendsThePixKeyAsTaxIdWithoutEmail)
{
  const billing::Outcome<FourBillPayoutFields> fields = payoutFields("12345678900", "12345678900", "player@example.com", "", "", "Joao Silva");
  ASSERT_TRUE(fields.ok());
  EXPECT_EQ(fields.value->pix_key(), std::optional<std::string>("12345678900"));
  EXPECT_EQ(fields.value->tax_id(), "12345678900");
  EXPECT_EQ(fields.value->tax_id_country(), std::optional<std::string>("BRA"));
  EXPECT_FALSE(fields.value->email().has_value());
  EXPECT_FALSE(fields.value->phone().has_value());
  EXPECT_EQ(fields.value->first_name(), std::optional<std::string>("Joao"));
  EXPECT_EQ(fields.value->last_name(), std::optional<std::string>("Silva"));
}

TEST(FourBillTest, MercadoPagoPayoutSendsDocumentEmailPhoneAndCbu)
{
  const billing::Outcome<FourBillPayoutFields> fields =
    payoutFields("", "20123456789", "player@example.com", "+5491100000000", "0000003100000000000001", "Maria de la Cruz");
  ASSERT_TRUE(fields.ok());
  EXPECT_FALSE(fields.value->pix_key().has_value());
  EXPECT_FALSE(fields.value->tax_id_country().has_value());
  EXPECT_EQ(fields.value->tax_id(), "20123456789");
  EXPECT_EQ(fields.value->email(), std::optional<std::string>("player@example.com"));
  EXPECT_EQ(fields.value->phone(), std::optional<std::string>("+5491100000000"));
  EXPECT_EQ(fields.value->cbuCvu(), std::optional<std::string>("0000003100000000000001"));
  EXPECT_EQ(fields.value->first_name(), std::optional<std::string>("Maria"));
  EXPECT_EQ(fields.value->last_name(), std::optional<std::string>("de la Cruz"));
}

TEST(FourBillTest, PayoutNameWithoutSpaceIsRefused)
{
  const billing::Outcome<FourBillPayoutFields> fields = payoutFields("", "20123456789", "", "", "", "Maria");
  ASSERT_FALSE(fields.ok());
  ASSERT_TRUE(fields.failure.has_value());
  EXPECT_EQ(fields.failure->code(), std::optional<std::string>("DepositInsufficientData"));
  EXPECT_EQ(fields.failure->description(), "Invalid full name provided");
}

// --- answers --------------------------------------------------------------------------------------------

TEST(FourBillTest, AnErrorRefusesUnlessItsCodeIsZero)
{
  EXPECT_FALSE(isRefusal(std::nullopt));
  EXPECT_FALSE(isRefusal(billing::expectValid(FourBillErrorValidator::create(FourBillError::Fields{.code = 0}), "FourBillError")));
  EXPECT_TRUE(isRefusal(billing::expectValid(FourBillErrorValidator::create(FourBillError::Fields{.code = 12}), "FourBillError")));
  EXPECT_TRUE(isRefusal(billing::expectValid(FourBillErrorValidator::create(FourBillError::Fields{.code = std::nullopt}), "FourBillError")));
}

TEST(FourBillTest, PayerIsFieldsOnTheWire)
{
  const nlohmann::json sent = nlohmann::json::parse(billing::providers::fourbill::requestToWire(R"({"amount":100,"payer":{"tax_id":"1"}})"), nullptr, false);
  ASSERT_TRUE(sent.is_object());
  EXPECT_TRUE(sent.contains("fields"));
  EXPECT_FALSE(sent.contains("payer"));

  const nlohmann::json read =
    nlohmann::json::parse(billing::providers::fourbill::answerFromWire(R"({"response":{"id":7,"status":1,"fields":{"tax_id":"1"}}})"), nullptr, false);
  ASSERT_TRUE(read.is_object());
  const auto response = read.find("response");
  ASSERT_NE(response, read.end());
  EXPECT_TRUE(response->contains("payer"));
  EXPECT_FALSE(response->contains("fields"));

  EXPECT_EQ(billing::providers::fourbill::answerFromWire("not json"), "not json");
}

} // namespace
