#include "generated/cpp/enums/PayplayStatusConversions.hpp"
#include "logic/crypto/Hashing.hpp"
#include "psps/payplay/PayplayErrorJson.hpp"
#include "psps/payplay/PayplaySignature.hpp"
#include "psps/payplay/PayplayStatuses.hpp"

#include <optional>
#include <string>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace
{

using billing_api::PayplayStatus;
using billing_api::TransactionType;

// The deposit callback of today's test (PayplayPpTests.cpp:9-48), its keys in the order received.
nlohmann::ordered_json vectorBody()
{
  return nlohmann::ordered_json{
    {"transaction",
     {
       {"id", "a04f8eeb-2c77-44e5-a1a5-14be6151b95b"},
       {"order_id", "03a732bc-b80c-4a8a-b8da-2b8a3b02436d"},
       {"external_order_id", "84f05afd-3ac0-4b3b-9341-0c33057a286f"},
       {"currency", "USDT"},
       {"visible_ticker", nullptr},
       {"value", "10"},
       {"is_internal", true},
       {"type", "DEPOSIT"},
       {"status", "COMPLETE"},
       {"hash", "internal_transaction_254e6813-f5ae-42c3-96b3-f8dd00b89e45"},
       {"created_at", "2025-11-08 21:00:06"},
       {"completed_at", "2025-11-08 21:00:06"},
       {"fee_amount", "0.09"},
       {"merchant_fee_amount", nullptr},
       {"fee_currency", "USDT"},
       {"fee_currency_visible_ticker", nullptr},
       {"is_min_fee_applied", false},
       {"decline_reason", nullptr},
       {"stock_orders", nlohmann::ordered_json::array()},
       {"received_after_conversion", nullptr},
       {"received_amount", nullptr},
       {"received_currency", "USDT"},
       {"external_currencies", nlohmann::ordered_json::array()},
       {"received_total", "9.91"},
       {"transaction_received_total", "9.910000"},
       {"external_id", nullptr},
       {"comment", nullptr},
     }},
    {"event_type", "transaction::was_final_exchange"},
  };
}

// The test key of today's test, not a real secret.
const std::string vectorKey       = "5c01a80f1c5d3a444f5d454d1c35a1ad4641dd0d0ae08241856fff165d99d8c2";
const std::string vectorSignature = "fd2cce11eda95d22c1ed799082a9e5bec8223d64554c84e3e1ac54ba9c6c9fed";

} // namespace

TEST(PayplayTest, SignatureMatchesTodaysVector)
{
  const std::optional<std::string> signature = billing::psps::payplay::getCallbackSignature(vectorBody(), vectorKey);
  ASSERT_TRUE(signature.has_value());
  EXPECT_EQ(*signature, vectorSignature);
}

TEST(PayplayTest, SignatureIsOverTheReserialisedBodyNotItsBytes)
{
  // The same body spaced out over lines: parsed in order and written again compact, it signs the same.
  // TODO(billing): the raw body is not what is signed today (bug 6).
  const std::string raw             = vectorBody().dump(2, ' ', false, nlohmann::ordered_json::error_handler_t::replace);
  const nlohmann::ordered_json body = nlohmann::ordered_json::parse(raw, nullptr, false);
  ASSERT_FALSE(body.is_discarded());
  EXPECT_EQ(billing::psps::payplay::getCallbackSignature(body, vectorKey), std::optional<std::string>(vectorSignature));
}

TEST(PayplayTest, SignedTextKeepsTheOrderAndEscapesSlashes)
{
  const nlohmann::ordered_json body = nlohmann::ordered_json::parse(R"({"z": "a\/b", "a": "c/d", "n": 1.50})", nullptr, false);
  ASSERT_FALSE(body.is_discarded());
  // Keys as received; every '/' written '\/', whether it came escaped or not; numbers as nlohmann prints them.
  EXPECT_EQ(billing::psps::payplay::getSignedText(body), R"({"z":"a\/b","a":"c\/d","n":1.5})");
  EXPECT_EQ(billing::psps::payplay::getCallbackSignature(body, "key"), billing::crypto::hmacSha256Hex("key", R"({"z":"a\/b","a":"c\/d","n":1.5})"));
}

TEST(PayplayTest, AnEmptyPayloadHasNoSignature)
{
  EXPECT_FALSE(billing::psps::payplay::getCallbackSignature(nlohmann::ordered_json::object(), vectorKey).has_value());
}

TEST(PayplayTest, StatusesAreReadOnlyAsPayplaySpellsThem)
{
  EXPECT_EQ(boxpp::fromString<PayplayStatus>("COMPLETE"), std::optional<PayplayStatus>(PayplayStatus::Complete));
  EXPECT_EQ(boxpp::fromString<PayplayStatus>("PENDING_WITHDRAWAL"), std::optional<PayplayStatus>(PayplayStatus::PendingWithdrawal));
  EXPECT_FALSE(boxpp::fromString<PayplayStatus>("Complete").has_value());
  EXPECT_FALSE(boxpp::fromString<PayplayStatus>("PendingWithdrawal").has_value());
  EXPECT_FALSE(boxpp::fromString<PayplayStatus>("").has_value());
}

TEST(PayplayTest, DepositStatuses)
{
  using billing::psps::payplay::getDepositRowType;
  EXPECT_EQ(getDepositRowType(PayplayStatus::Complete), TransactionType::DepositWebhookApprovedByPaymentProvider);
  EXPECT_EQ(getDepositRowType(PayplayStatus::Init), TransactionType::DepositWebhookAwaitFiatSent);
  EXPECT_EQ(getDepositRowType(PayplayStatus::Open), TransactionType::DepositWebhookAwaitFiatReceived);
  EXPECT_FALSE(getDepositRowType(PayplayStatus::Declined).has_value());
  EXPECT_FALSE(getDepositRowType(PayplayStatus::PendingWithdrawal).has_value());
}

TEST(PayplayTest, PayoutStatuses)
{
  using billing::psps::payplay::getWithdrawalRowType;
  EXPECT_EQ(getWithdrawalRowType(PayplayStatus::Complete), TransactionType::WithdrawalWebhookApprovedByPaymentProvider);
  EXPECT_EQ(getWithdrawalRowType(PayplayStatus::Declined), TransactionType::WithdrawalWebhookDeclinedByPaymentProvider);
  EXPECT_EQ(getWithdrawalRowType(PayplayStatus::PendingWithdrawal), TransactionType::WithdrawalWebhookQueuedByPaymentProvider);
  EXPECT_FALSE(getWithdrawalRowType(PayplayStatus::Init).has_value());
  EXPECT_FALSE(getWithdrawalRowType(PayplayStatus::Open).has_value());
}

TEST(PayplayTest, ErrorJsonIsTodaysErrorObject)
{
  EXPECT_EQ(billing::psps::payplay::getErrorJson(2, "to base currency funds: no rate"),
            R"({"error":{"code":2,"description":"to base currency funds: no rate"}})");
}
