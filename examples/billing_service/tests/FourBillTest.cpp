#include "generated/cpp/models/psps/FourBillErrorValidator.hpp"
#include "generated/cpp/models/psps/FourBillMethodSettingsValidator.hpp"
#include "generated/cpp/models/storage/PspDataValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "psps/fourbill/FourBillAmounts.hpp"
#include "psps/fourbill/FourBillAuthentication.hpp"
#include "psps/fourbill/FourBillRefusals.hpp"
#include "psps/fourbill/FourBillRequests.hpp"
#include "psps/fourbill/FourBillStatusMapping.hpp"
#include "psps/fourbill/FourBillWireNames.hpp"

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

using billing::psps::fourbill::getAuthHash;
using billing::psps::fourbill::getAuthOf;
using billing::psps::fourbill::getDepositCredit;
using billing::psps::fourbill::getDepositFee;
using billing::psps::fourbill::getDepositRowType;
using billing::psps::fourbill::getDepositTotal;
using billing::psps::fourbill::getLocaleFor;
using billing::psps::fourbill::getPayeeName;
using billing::psps::fourbill::getPayoutFee;
using billing::psps::fourbill::getPayoutFields;
using billing::psps::fourbill::getPayoutTotal;
using billing::psps::fourbill::getStatusOf;
using billing::psps::fourbill::getWithdrawalRowType;
using billing::psps::fourbill::isRefusal;
using billing::psps::fourbill::withUuid;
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
PspData getPsp(billing_api::PspId id, billing_api::Currency currency, double depositRatio, double withdrawalRatio)
{
  return billing::expectValid(PspDataValidator::create({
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
                              "PspData");
}

PspData pix()
{
  return getPsp(billing_api::PspId::FourBillPix, billing_api::Currency::BRL, 0.03, 0.03);
}

PspData mercadoPago()
{
  return getPsp(billing_api::PspId::FourBillMercadoPago, billing_api::Currency::ARS, 0.07, 0.035);
}

// --- the auth object ------------------------------------------------------------------------------------

TEST(FourBillTest, AuthHashIsLowerHexMd5OfPointSecretAndKey)
{
  EXPECT_EQ(getAuthHash(12345, "s3cr3t", 1700000000), billing_api::Md5Hash::create(std::string("94b838d0584962da468f0a55781a332d")).value);
  EXPECT_EQ(getAuthHash(70, "secret_key_example", 1734186000), billing_api::Md5Hash::create(std::string("e4098f7ae80da78433892459d649409e")).value);
}

TEST(FourBillTest, AuthObjectCarriesTheKeyThePointAndTheHash)
{
  const FourBillMethodSettings method = billing::expectValid(FourBillMethodSettingsValidator::create({
                                                               .secret_key        = "s3cr3t",
                                                               .payin_service_id  = 1,
                                                               .payout_service_id = 2,
                                                               .point_id          = 12345,
                                                               .wallet_id         = 3,
                                                             }),
                                                             "FourBillMethodSettings");

  const std::optional<FourBillAuth> authOf = getAuthOf(method, 1700000000);
  ASSERT_TRUE(authOf.has_value());
  EXPECT_EQ(authOf->key(), 1700000000U);
  EXPECT_EQ(authOf->point(), 12345U);
  EXPECT_EQ(authOf->hash().value(), "94b838d0584962da468f0a55781a332d");
}

// --- statuses -------------------------------------------------------------------------------------------

TEST(FourBillTest, StatusNumbersAreTodaysTable)
{
  EXPECT_EQ(getStatusOf(0), std::optional<FourBillStatus>(FourBillStatus::New));
  EXPECT_EQ(getStatusOf(1), std::optional<FourBillStatus>(FourBillStatus::Success));
  EXPECT_EQ(getStatusOf(2), std::optional<FourBillStatus>(FourBillStatus::Failed));
  EXPECT_EQ(getStatusOf(3), std::optional<FourBillStatus>(FourBillStatus::Cancelled));
  EXPECT_EQ(getStatusOf(4), std::optional<FourBillStatus>(FourBillStatus::Reversed));
  EXPECT_EQ(getStatusOf(5), std::optional<FourBillStatus>(FourBillStatus::Expired));
  EXPECT_EQ(getStatusOf(6), std::optional<FourBillStatus>(FourBillStatus::Authorized));
  EXPECT_EQ(getStatusOf(10), std::optional<FourBillStatus>(FourBillStatus::Pending));
  EXPECT_FALSE(getStatusOf(-1).has_value());
  EXPECT_FALSE(getStatusOf(7).has_value());
  EXPECT_FALSE(getStatusOf(256 + 1).has_value());
}

TEST(FourBillTest, DepositStatusesWriteTodaysRows)
{
  EXPECT_EQ(getDepositRowType(1).value, std::optional<TransactionType>(TransactionType::DepositWebhookApprovedByPaymentProvider));
  EXPECT_EQ(getDepositRowType(2).value, std::optional<TransactionType>(TransactionType::DepositRequestedByPlayerFailed));
  EXPECT_EQ(getDepositRowType(3).value, std::optional<TransactionType>(TransactionType::DepositWebhookDeclinedByPaymentProvider));
  EXPECT_EQ(getDepositRowType(10).value, std::optional<TransactionType>(TransactionType::DepositWebhookAwaitFiatReceived));
  EXPECT_EQ(getDepositRowType(5).value, std::optional<TransactionType>(TransactionType::DepositLinkExpired));
}

TEST(FourBillTest, UnhandledDepositStatusesAreIncorrectWebhookStatus)
{
  for (const std::int64_t code : std::vector<std::int64_t>{0, 4, 6, 7, -1})
  {
    const boxpp::ServiceResult<TransactionType> depositRowType = getDepositRowType(code);
    ASSERT_FALSE(depositRowType.ok()) << code;
    ASSERT_TRUE(depositRowType.error.has_value());
    EXPECT_EQ(depositRowType.error->type(), boxpp::ServiceErrorType::BadRequest);
    EXPECT_EQ(depositRowType.error->code(), std::optional<std::string>("IncorrectDepositWebhookStatus"));
  }

  const boxpp::ServiceResult<TransactionType> depositRowType = getDepositRowType(-1);
  ASSERT_TRUE(depositRowType.error.has_value());
  EXPECT_EQ(depositRowType.error->message(), "Failed to determine payment status - payment status is invalid or empty.");
  const boxpp::ServiceResult<TransactionType> reversed = getDepositRowType(4);
  ASSERT_TRUE(reversed.error.has_value());
  EXPECT_EQ(reversed.error->message(), "Failed to determine payment status. Received status code: ");
}

TEST(FourBillTest, PayoutStatusesWriteTodaysRows)
{
  EXPECT_EQ(getWithdrawalRowType(1).value, std::optional<TransactionType>(TransactionType::WithdrawalWebhookApprovedByPaymentProvider));
  EXPECT_EQ(getWithdrawalRowType(2).value, std::optional<TransactionType>(TransactionType::WithdrawalWebhookDeclinedByPaymentProvider));
  EXPECT_EQ(getWithdrawalRowType(3).value, std::optional<TransactionType>(TransactionType::WithdrawalWebhookDeclinedByPaymentProvider));
  EXPECT_EQ(getWithdrawalRowType(10).value, std::optional<TransactionType>(TransactionType::WithdrawalWebhookQueuedByPaymentProvider));
  // Bug 4, kept: an expired payout is a deposit's DepositLinkExpired.
  EXPECT_EQ(getWithdrawalRowType(5).value, std::optional<TransactionType>(TransactionType::DepositLinkExpired));
  for (const std::int64_t code : std::vector<std::int64_t>{0, 4, 6, 99})
  {
    const boxpp::ServiceResult<TransactionType> withdrawalRowType = getWithdrawalRowType(code);
    ASSERT_TRUE(withdrawalRowType.error.has_value()) << code;
    EXPECT_EQ(withdrawalRowType.error->code(), std::optional<std::string>("IncorrectWithdrawalWebhookStatus"));
  }
}

// --- amounts --------------------------------------------------------------------------------------------

TEST(FourBillTest, DepositGrossesUpTheFeeAndRoundsUp)
{
  // 10000 / 0.97 − 10000 = 309.28 → 310; 10000 / 0.93 − 10000 = 752.69 → 753.
  EXPECT_EQ(getDepositFee(pix(), 10000), 310);
  EXPECT_EQ(getDepositTotal(10000, 310), std::optional<std::int64_t>(10310));
  EXPECT_EQ(getDepositFee(mercadoPago(), 10000), 753);
  EXPECT_EQ(getDepositFee(pix(), 0), 0);
}

TEST(FourBillTest, PayoutFeeIsTheDepositFeeAsToday)
{
  // Bug 1, kept: Mercado Pago's 0.035 withdrawal ratio is ignored, the deposit's 0.07 grossed up is taken.
  EXPECT_EQ(getPayoutFee(mercadoPago(), 10000), 753);
  EXPECT_EQ(getPayoutTotal(10000, 753), std::optional<std::int64_t>(9247));
  EXPECT_EQ(getPayoutFee(pix(), 10000), 310);
  EXPECT_EQ(getPayoutTotal(10000, 310), std::optional<std::int64_t>(9690));
}

TEST(FourBillTest, DepositCreditIsPaidLessFee)
{
  EXPECT_EQ(getDepositCredit(2000, 62), std::optional<std::int64_t>(1938));
  EXPECT_EQ(getDepositCredit(0, 62), std::optional<std::int64_t>(-62));
  EXPECT_FALSE(getDepositCredit(std::numeric_limits<std::int64_t>::min(), 1).has_value());
  EXPECT_FALSE(getDepositTotal(std::numeric_limits<std::int64_t>::max(), 1).has_value());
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

  EXPECT_EQ(getLocaleFor(strong<billing_api::LanguageCode>(std::string("pt")), available), "pt");
  EXPECT_EQ(getLocaleFor(strong<billing_api::LanguageCode>(std::string("es")), available), "en");
  EXPECT_EQ(getLocaleFor(std::nullopt, available), "en");
}

TEST(FourBillTest, CardHolderNameSplitsAtTheFirstSpace)
{
  const std::optional<FourBillPayeeName> payeeName = getPayeeName("Maria de la Cruz");
  ASSERT_TRUE(payeeName.has_value());
  EXPECT_EQ(payeeName->first_name(), "Maria");
  EXPECT_EQ(payeeName->last_name(), "de la Cruz");
  EXPECT_FALSE(getPayeeName("Maria").has_value());
}

TEST(FourBillTest, PixPayoutSendsThePixKeyAsTaxIdWithoutEmail)
{
  const boxpp::ServiceResult<FourBillPayoutFields> payoutFields = getPayoutFields("12345678900", "12345678900", "player@example.com", "", "", "Joao Silva");
  ASSERT_TRUE(payoutFields.ok());
  EXPECT_EQ(payoutFields.value->pix_key(), std::optional<std::string>("12345678900"));
  EXPECT_EQ(payoutFields.value->tax_id(), "12345678900");
  EXPECT_EQ(payoutFields.value->tax_id_country(), std::optional<std::string>("BRA"));
  EXPECT_FALSE(payoutFields.value->email().has_value());
  EXPECT_FALSE(payoutFields.value->phone().has_value());
  EXPECT_EQ(payoutFields.value->first_name(), std::optional<std::string>("Joao"));
  EXPECT_EQ(payoutFields.value->last_name(), std::optional<std::string>("Silva"));
}

TEST(FourBillTest, MercadoPagoPayoutSendsDocumentEmailPhoneAndCbu)
{
  const boxpp::ServiceResult<FourBillPayoutFields> fields =
    getPayoutFields("", "20123456789", "player@example.com", "+5491100000000", "0000003100000000000001", "Maria de la Cruz");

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
  const boxpp::ServiceResult<FourBillPayoutFields> payoutFields = getPayoutFields("", "20123456789", "", "", "", "Maria");
  ASSERT_FALSE(payoutFields.ok());
  ASSERT_TRUE(payoutFields.error.has_value());
  EXPECT_EQ(payoutFields.error->code(), std::optional<std::string>("DepositInsufficientData"));
  EXPECT_EQ(payoutFields.error->message(), "Invalid full name provided");
}

// --- answers --------------------------------------------------------------------------------------------

TEST(FourBillTest, AnErrorRefusesUnlessItsCodeIsZero)
{
  EXPECT_FALSE(isRefusal(std::nullopt));
  EXPECT_FALSE(isRefusal(billing::expectValid(FourBillErrorValidator::create({.code = 0}), "FourBillError")));
  EXPECT_TRUE(isRefusal(billing::expectValid(FourBillErrorValidator::create({.code = 12}), "FourBillError")));
  EXPECT_TRUE(isRefusal(billing::expectValid(FourBillErrorValidator::create({.code = std::nullopt}), "FourBillError")));
}

TEST(FourBillTest, PayerIsFieldsOnTheWire)
{
  const nlohmann::json sent = nlohmann::json::parse(billing::psps::fourbill::requestToWire(R"({"amount":100,"payer":{"tax_id":"1"}})"), nullptr, false);
  ASSERT_TRUE(sent.is_object());
  EXPECT_TRUE(sent.contains("fields"));
  EXPECT_FALSE(sent.contains("payer"));

  const nlohmann::json read =
    nlohmann::json::parse(billing::psps::fourbill::answerFromWire(R"({"response":{"id":7,"status":1,"fields":{"tax_id":"1"}}})"), nullptr, false);

  ASSERT_TRUE(read.is_object());
  const auto response = read.find("response");
  ASSERT_NE(response, read.end());
  EXPECT_TRUE(response->contains("payer"));
  EXPECT_FALSE(response->contains("fields"));

  EXPECT_EQ(billing::psps::fourbill::answerFromWire("not json"), "not json");
}

} // namespace
