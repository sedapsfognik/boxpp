#include "billing/providers/monofop/MonoFopDestination.hpp"
#include "billing/providers/monofop/MonoFopSignature.hpp"
#include "billing/providers/monofop/MonoFopStatusMap.hpp"
#include "billing/transport/FormEncoding.hpp"

#include <map>
#include <string>

#include <gtest/gtest.h>

namespace
{

using billing::providers::monofop::isTrueDepositStatusOrder;
using billing::providers::monofop::transactionTypeOf;
using billing::providers::monofop::transactionUuidText;
using billing::providers::monofop::verifySignature;
using billing_api::TransactionType;

// account_service's VerificationTests vectors (api/tests/src/tests/VerificationTests.cpp): a Monobank key,
// a webhook body as Monobank sent it, and its X-Sign.
constexpr std::string_view monobankKey =
  "LS0tLS1CRUdJTiBQVUJMSUMgS0VZLS0tLS0KTUZrd0V3WUhLb1pJemowQ0FRWUlLb1pJemowREFRY0RRZ0FFc05mWXpNR1hIM2VXVHkzWnFuVzVrM3luVG5CYgpnc3pXWnhkOStObEtveDUzbUZEVTJONmU0RlBaWmsvQmhqamgwdTljZjVFL3JQaU1EQnJpajJFR1h3PT0KLS0tLS1FTkQgUFVCTElDIEtFWS0tLS0tCg==";
constexpr std::string_view xSign = "MEQCIE1/3tEMxm1FM3JJdSn+9dZmL6DyX6zyuIu0BQ/MOPlTAiAs+3ru2gdeXnm4eOGwNS53jfVnRfF0apqfQgC7EYiMzQ==";
constexpr std::string_view signedBody =
  R"({"invoiceId":"2409219PLR8pee81K8B4","status":"created","amount":102,"ccy":840,"createdDate":"2024-09-21T17:18:53Z","modifiedDate":"2024-09-21T17:18:53Z","reference":"a31e410c-9c7f-4713-9f4b-396843129f62","destination":"CastaGPT tokens"})";

TEST(MonoFopTest, statusesMapToTodaysRows)
{
  EXPECT_EQ(transactionTypeOf("created"), TransactionType::DepositWebhookAwaitFiatSent);
  EXPECT_EQ(transactionTypeOf("processing"), TransactionType::DepositWebhookAwaitFiatReceived);
  EXPECT_EQ(transactionTypeOf("hold"), TransactionType::DepositWebhookDispute);
  EXPECT_EQ(transactionTypeOf("reversed"), TransactionType::DepositWebhookDispute);
  EXPECT_EQ(transactionTypeOf("success"), TransactionType::DepositWebhookApprovedByPaymentProvider);
  EXPECT_EQ(transactionTypeOf("failure"), TransactionType::DepositWebhookDeclinedByPaymentProvider);
  EXPECT_EQ(transactionTypeOf("expired"), TransactionType::DepositLinkExpired);
}

TEST(MonoFopTest, anOtherStatusIsInvalid)
{
  EXPECT_EQ(transactionTypeOf(""), TransactionType::Invalid);
  EXPECT_EQ(transactionTypeOf("refunded"), TransactionType::Invalid);
  // Only Monobank's spelling: the enum value's own name is not a status.
  EXPECT_EQ(transactionTypeOf("Success"), TransactionType::Invalid);
}

TEST(MonoFopTest, theOnlySuccessPathIsLinkCreatedProcessingSuccess)
{
  EXPECT_TRUE(isTrueDepositStatusOrder(TransactionType::DepositLinkGeneratedByPaymentProvider, TransactionType::DepositWebhookAwaitFiatSent));
  EXPECT_TRUE(isTrueDepositStatusOrder(TransactionType::DepositWebhookAwaitFiatSent, TransactionType::DepositWebhookAwaitFiatReceived));
  EXPECT_TRUE(isTrueDepositStatusOrder(TransactionType::DepositWebhookAwaitFiatReceived, TransactionType::DepositWebhookApprovedByPaymentProvider));
  // Today's table is too strict (bug #3), kept: success right after created is refused.
  EXPECT_FALSE(isTrueDepositStatusOrder(TransactionType::DepositWebhookAwaitFiatSent, TransactionType::DepositWebhookApprovedByPaymentProvider));
  EXPECT_FALSE(isTrueDepositStatusOrder(TransactionType::DepositWebhookDispute, TransactionType::DepositWebhookApprovedByPaymentProvider));
}

TEST(MonoFopTest, aRepeatedStatusIsRefused)
{
  EXPECT_FALSE(isTrueDepositStatusOrder(TransactionType::DepositWebhookApprovedByPaymentProvider, TransactionType::DepositWebhookApprovedByPaymentProvider));
  EXPECT_FALSE(isTrueDepositStatusOrder(TransactionType::DepositWebhookAwaitFiatSent, TransactionType::DepositWebhookAwaitFiatSent));
}

TEST(MonoFopTest, declinesAndExpiriesFollowTheirRows)
{
  EXPECT_TRUE(isTrueDepositStatusOrder(TransactionType::DepositWebhookDispute, TransactionType::DepositWebhookDeclinedByPaymentProvider));
  EXPECT_FALSE(isTrueDepositStatusOrder(TransactionType::DepositLinkGeneratedByPaymentProvider, TransactionType::DepositWebhookDeclinedByPaymentProvider));
  EXPECT_TRUE(isTrueDepositStatusOrder(TransactionType::DepositWebhookAwaitFiatReceived, TransactionType::DepositLinkExpired));
  EXPECT_FALSE(isTrueDepositStatusOrder(TransactionType::DepositWebhookAwaitFiatSent, TransactionType::DepositLinkExpired));
}

TEST(MonoFopTest, anUnknownStatusPassesTheOrderCheck)
{
  // Bug #4, kept: the webhook fails afterwards.
  EXPECT_TRUE(isTrueDepositStatusOrder(TransactionType::DepositWebhookApprovedByPaymentProvider, TransactionType::Invalid));
}

TEST(MonoFopTest, theUuidIsTheLastWordOfDestination)
{
  EXPECT_EQ(transactionUuidText("CastaGPT tokens a31e410c-9c7f-4713-9f4b-396843129f62"), "a31e410c-9c7f-4713-9f4b-396843129f62");
  EXPECT_EQ(transactionUuidText("a31e410c-9c7f-4713-9f4b-396843129f62"), "a31e410c-9c7f-4713-9f4b-396843129f62");
  EXPECT_EQ(transactionUuidText("CastaGPT tokens "), "");
  EXPECT_EQ(transactionUuidText(""), "");
}

TEST(MonoFopTest, xSignVerifiesTheBodyAsReceived)
{
  EXPECT_TRUE(verifySignature(xSign, monobankKey, signedBody));
}

TEST(MonoFopTest, xSignFailsForAnotherBody)
{
  EXPECT_FALSE(verifySignature(xSign, monobankKey, "INVALID_INPUT_BODY"));
  // One byte more (a space, as a re-serialisation might add) is another body.
  EXPECT_FALSE(verifySignature(xSign, monobankKey, std::string(signedBody) + " "));
}

TEST(MonoFopTest, xSignFailsForABadKeyOrSignature)
{
  EXPECT_FALSE(verifySignature(xSign, "INVALID_PUBLIC_KEY", signedBody));
  EXPECT_FALSE(verifySignature("RANDOM_SIGN_DATA", monobankKey, signedBody));
  EXPECT_FALSE(verifySignature("", monobankKey, signedBody));
}

TEST(MonoFopTest, theCastaPayFormIsAlphabeticalAndPercentEncoded)
{
  const std::map<std::string, std::string> fields{
    {"amount", "10.21"},
    {"email", "player+1@example.com"},
    {"order_id", "a31e410c-9c7f-4713-9f4b-396843129f62"},
    {"redirect_url", "https://example.com/depositresult?order_id=a31e410c-9c7f-4713-9f4b-396843129f62"},
    {"webhook_url", "https://api.example.com/casta_pay/deposit_webhook"},
  };
  EXPECT_EQ(billing::encodeForm(fields),
            "amount=10.21&email=player%2B1%40example.com&order_id=a31e410c-9c7f-4713-9f4b-396843129f62"
            "&redirect_url=https%3A%2F%2Fexample.com%2Fdepositresult%3Forder_id%3Da31e410c-9c7f-4713-9f4b-396843129f62"
            "&webhook_url=https%3A%2F%2Fapi.example.com%2Fcasta_pay%2Fdeposit_webhook");
}

} // namespace
