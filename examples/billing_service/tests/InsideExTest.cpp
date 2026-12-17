#include "billing/crypto/Hashing.hpp"
#include "billing/psps/insideex/InsideExCardMask.hpp"
#include "billing/psps/insideex/InsideExErrorJson.hpp"
#include "billing/psps/insideex/InsideExSignature.hpp"
#include "billing/psps/insideex/InsideExStatuses.hpp"
#include "generated/cpp/enums/InsideExStatusConversions.hpp"

#include <optional>
#include <string>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace
{

using billing_api::InsideExStatus;
using billing_api::TransactionType;

// The callback `data` of today's test (InsideExPpTests.cpp:82-109).
nlohmann::json vectorData()
{
  return nlohmann::json{
    {"amount", "321.0000000000"},
    {"amount_init", "321.0000000000"},
    {"amount_uah", "321.0000000000"},
    {"amount_usdt", "0.2622549020"},
    {"close_date", "2025-04-28T10:13:47.080Z"},
    {"course", "1224.0000000000"},
    {"currency", "ARS"},
    {"customer_id", "99999999"},
    {"fee", "7.0000000000"},
    {"fee_usdt", "0.0183578431"},
    {"order_id", "1f6b1486-9f70-455d-8c73-304c5ad0a903"},
    {"start_date", "2025-04-28T10:13:47.080Z"},
    {"status", "PENDING"},
    {"transaction_id", "U2FsdGVkX1/9MO/nuyk05eN/YyojF4oNrjOMYpHQAKo="},
  };
}

// Today's test's data with a made-up key (today's key stays out of this repository; the algorithm reproduces
// today's vector with it).
const std::string vectorKey       = "test-insideex-api-key-made-up-for-billing";
const std::string vectorSignature = "1f472657fc6f1144ecac49ce1667cd2da5fb5adb0c3ca7d89197ce19a07c7ffd";

} // namespace

TEST(InsideExTest, SignatureMatchesTodaysVector)
{
  const std::optional<std::string> signature = billing::psps::insideex::callbackSignature(vectorData(), vectorKey);
  ASSERT_TRUE(signature.has_value());
  EXPECT_EQ(*signature, vectorSignature);
}

TEST(InsideExTest, SignatureSortsKeysAndIgnoresTheBodysLayout)
{
  // The same data as InsideEx might send it: keys in another order, spaced out. The signature is over the
  // parsed object, keys sorted, so it is the same.
  const std::string text    = R"({ "status": "PENDING", "transaction_id": "U2FsdGVkX1/9MO/nuyk05eN/YyojF4oNrjOMYpHQAKo=",
    "amount": "321.0000000000", "amount_init": "321.0000000000", "amount_uah": "321.0000000000",
    "amount_usdt": "0.2622549020", "close_date": "2025-04-28T10:13:47.080Z", "course": "1224.0000000000",
    "currency": "ARS", "customer_id": "99999999", "fee": "7.0000000000", "fee_usdt": "0.0183578431",
    "order_id": "1f6b1486-9f70-455d-8c73-304c5ad0a903", "start_date": "2025-04-28T10:13:47.080Z" })";
  const nlohmann::json data = nlohmann::json::parse(text, nullptr, false);
  ASSERT_FALSE(data.is_discarded());
  const std::optional<std::string> signature = billing::psps::insideex::callbackSignature(data, vectorKey);
  ASSERT_TRUE(signature.has_value());
  EXPECT_EQ(*signature, vectorSignature);
}

TEST(InsideExTest, SignedTextIsTheCompactSortedArrayWithoutAnyWhitespace)
{
  const nlohmann::json data = nlohmann::json{
    {"b", "two words"},
    {"a", "x/y"},
  };

  // Whitespace inside values and the key goes too; '/' is not escaped.
  EXPECT_EQ(billing::psps::insideex::signedText(data, "a key"), R"([{"a":"x/y","b":"twowords"},"akey"])");
  const std::optional<std::string> digest = billing::crypto::sha256Hex(R"([{"a":"x/y","b":"twowords"},"akey"])");
  ASSERT_TRUE(digest.has_value());
  EXPECT_EQ(billing::psps::insideex::callbackSignature(data, "a key"), digest);
}

TEST(InsideExTest, StatusesAreReadOnlyAsInsideExSpellsThem)
{
  EXPECT_EQ(boxpp::fromString<InsideExStatus>("PAID"), std::optional<InsideExStatus>(InsideExStatus::Paid));
  EXPECT_EQ(boxpp::fromString<InsideExStatus>("CANCELED"), std::optional<InsideExStatus>(InsideExStatus::Canceled));
  EXPECT_FALSE(boxpp::fromString<InsideExStatus>("Paid").has_value());
  EXPECT_FALSE(boxpp::fromString<InsideExStatus>("paid").has_value());
  EXPECT_FALSE(boxpp::fromString<InsideExStatus>("").has_value());
}

TEST(InsideExTest, DepositStatuses)
{
  using billing::psps::insideex::depositRowType;
  EXPECT_EQ(depositRowType(InsideExStatus::Paid), TransactionType::DepositWebhookApprovedByPaymentProvider);
  EXPECT_EQ(depositRowType(InsideExStatus::Canceled), TransactionType::DepositWebhookDeclinedByPaymentProvider);
  EXPECT_EQ(depositRowType(InsideExStatus::Pending), TransactionType::DepositWebhookAwaitFiatSent);
  EXPECT_EQ(depositRowType(InsideExStatus::Processing), TransactionType::DepositWebhookAwaitFiatReceived);
  EXPECT_EQ(depositRowType(InsideExStatus::Expired), TransactionType::DepositLinkExpired);
  EXPECT_EQ(depositRowType(InsideExStatus::Dispute), TransactionType::DepositWebhookDispute);
  EXPECT_FALSE(depositRowType(InsideExStatus::Confirmed).has_value());
}

TEST(InsideExTest, PayoutStatuses)
{
  using billing::psps::insideex::withdrawalRowType;
  EXPECT_EQ(withdrawalRowType(InsideExStatus::Confirmed), TransactionType::WithdrawalWebhookApprovedByPaymentProvider);
  EXPECT_EQ(withdrawalRowType(InsideExStatus::Canceled), TransactionType::WithdrawalWebhookDeclinedByPaymentProvider);
  EXPECT_EQ(withdrawalRowType(InsideExStatus::Pending), TransactionType::WithdrawalWebhookQueuedByPaymentProvider);
  // Bug B6, kept: an expired payout is a deposit type.
  EXPECT_EQ(withdrawalRowType(InsideExStatus::Expired), TransactionType::DepositLinkExpired);
  EXPECT_FALSE(withdrawalRowType(InsideExStatus::Processing).has_value());
  EXPECT_FALSE(withdrawalRowType(InsideExStatus::Paid).has_value());
  EXPECT_FALSE(withdrawalRowType(InsideExStatus::Dispute).has_value());
}

TEST(InsideExTest, PocketAddressIsStoredMasked)
{
  using billing::psps::insideex::maskedPocketAddress;
  EXPECT_EQ(maskedPocketAddress("4111111111111111"), "411111+1111");
  EXPECT_EQ(maskedPocketAddress("0000003100012345678901"), "000000+8901");
  EXPECT_EQ(maskedPocketAddress("12345"), "*****");
  EXPECT_EQ(maskedPocketAddress(""), "");
}

TEST(InsideExTest, ErrorJsonIsTodaysErrorObject)
{
  EXPECT_EQ(billing::psps::insideex::errorJson(16, "to payment currency funds: no rate"),
            R"({"error":{"code":16,"description":"to payment currency funds: no rate"}})");
}
