// The legacy "mandatory methods" split (today's getMandatoryWithdrawalMethods and the V1 request,
// WithdrawalAPI.cpp:402-517, 2601-2658).

#include "billing/withdrawals/MandatoryMethods.hpp"

#include "billing/core/ExpectValid.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/MoneyConfigValidator.hpp"
#include "generated/cpp/models/WithdrawalMethodValidator.hpp"
#include "generated/cpp/models/storage/PaymentTransactionDataValidator.hpp"

#include <chrono>
#include <map>

#include <boxpp/Fatal.hpp>
#include <boxpp/types/UuidGeneration.hpp>
#include <gtest/gtest.h>

namespace
{

using billing_api::TransactionType;

const MoneyConfig usd = billing::expectValid(MoneyConfigValidator::create(MoneyConfig::Fields{
                                               .money_type_id = billing_api::MoneyType::RealMoney,
                                               .currency_id   = billing_api::Currency::USD,
                                             }),
                                             "MoneyConfig");

billing_api::PlayerPaymentMethodId methodId(std::int64_t value)
{
  const std::optional<billing_api::PlayerPaymentMethodId> made = billing_api::PlayerPaymentMethodId::create(value).value;
  if (!made)
  {
    boxpp::fatal("test value refused");
  }
  return *made;
}

WithdrawalMethod method(std::int64_t id, const std::string& data, std::int64_t amount)
{
  const std::optional<billing_api::CentsOrZero> cents = billing_api::CentsOrZero::create(amount).value;
  if (!cents)
  {
    boxpp::fatal("test value refused");
  }
  return billing::expectValid(WithdrawalMethodValidator::create(WithdrawalMethod::Fields{
                                .deposit_id               = std::nullopt,
                                .player_payment_method_id = methodId(id),
                                .psp_id                   = billing_api::PspId::Payplay,
                                .account                  = data,
                                .funds                    = billing::expectValid(FundsOrZeroValidator::create(FundsOrZero::Fields{
                                                                                   .money_type_id = billing_api::MoneyType::RealMoney,
                                                                                   .currency_id   = billing_api::Currency::USD,
                                                                                   .amount        = *cents,
                                                              }),
                                                              "FundsOrZero"),
                              }),
                              "WithdrawalMethod");
}

PaymentTransactionData row(std::int64_t id, TransactionType type, std::int64_t method, std::int64_t amount, billing_api::Currency currency)
{
  const std::optional<billing_api::PaymentTransactionRowId> rowId = billing_api::PaymentTransactionRowId::create(id).value;
  const std::optional<billing_api::PlayerId> player               = billing_api::PlayerId::create(42).value;
  const std::optional<billing_api::Cents> cents                   = billing_api::Cents::create(amount).value;
  const std::optional<billing_api::CentsOrZero> zero              = billing_api::CentsOrZero::create(0).value;
  if (!rowId || !player || !cents || !zero)
  {
    boxpp::fatal("test values refused");
  }
  return billing::expectValid(PaymentTransactionDataValidator::create(PaymentTransactionData::Fields{
                                .id                       = *rowId,
                                .uuid                     = boxpp::generateUuid(),
                                .player_id                = *player,
                                .type_id                  = type,
                                .money_type_id            = billing_api::MoneyType::RealMoney,
                                .currency_id              = currency,
                                .amount                   = *cents,
                                .fee                      = *zero,
                                .country_tax              = *zero,
                                .psp_id                   = billing_api::PspId::Payplay,
                                .player_payment_method_id = methodId(method),
                                .created_at               = std::chrono::system_clock::now(),
                              }),
                              "PaymentTransactionData");
}

std::vector<std::int64_t> amountsOf(const std::vector<WithdrawalMethod>& methods)
{
  std::vector<std::int64_t> amounts;
  for (const WithdrawalMethod& each : methods)
  {
    amounts.push_back(each.funds().amount().value());
  }
  return amounts;
}

} // namespace

TEST(MandatoryMethodsTest, DepositsLessPayoutsFromTheFront)
{
  const std::map<std::int64_t, std::string> data{{1, R"({"account":"card-a"})"}, {2, R"({"account":"card-b"})"}};
  const std::vector<PaymentTransactionData> rows{
    row(10, TransactionType::DepositWebhookApprovedByPaymentProvider, 1, 3000, billing_api::Currency::USD),
    row(11, TransactionType::DepositWebhookApprovedByPaymentProvider, 2, 2000, billing_api::Currency::USD),
    row(12, TransactionType::DepositWebhookApprovedByPaymentProvider, 1, 1000, billing_api::Currency::EUR), // another money config
    row(13, TransactionType::DepositWebhookApprovedByPaymentProvider, 3, 1000, billing_api::Currency::USD), // no payment method row
    row(14, TransactionType::WithdrawalWebhookApprovedByPaymentProvider, 1, 1200, billing_api::Currency::USD),
    row(15, TransactionType::WithdrawalWebhookApprovedByPaymentProvider, 2, 500, billing_api::Currency::USD), // front is method 1: ignored
  };
  const billing::Outcome<std::vector<WithdrawalMethod>> methods = billing::withdrawals::mandatoryMethods(rows, data, usd);
  ASSERT_TRUE(methods.ok());
  EXPECT_EQ(amountsOf(*methods.value), (std::vector<std::int64_t>{1800, 2000}));
  EXPECT_EQ(methods.value->at(0).deposit_id()->value(), 10);
  EXPECT_EQ(methods.value->at(0).account(), R"({"account":"card-a"})");
}

TEST(MandatoryMethodsTest, APayoutConsumesWholeDeposits)
{
  const std::map<std::int64_t, std::string> data{{1, R"({"account":"card-a"})"}};
  const std::vector<PaymentTransactionData> rows{
    row(10, TransactionType::DepositWebhookApprovedByPaymentProvider, 1, 1000, billing_api::Currency::USD),
    row(11, TransactionType::DepositWebhookApprovedByPaymentProvider, 1, 1000, billing_api::Currency::USD),
    row(12, TransactionType::WithdrawalWebhookApprovedByPaymentProvider, 1, 1500, billing_api::Currency::USD),
  };
  const billing::Outcome<std::vector<WithdrawalMethod>> methods = billing::withdrawals::mandatoryMethods(rows, data, usd);
  ASSERT_TRUE(methods.ok());
  EXPECT_EQ(amountsOf(*methods.value), (std::vector<std::int64_t>{500}));
}

TEST(MandatoryMethodsTest, RemainingAndCover)
{
  const std::vector<WithdrawalMethod> methods{method(1, "{}", 1000), method(2, "{}", 2000), method(3, "{}", 500)};
  EXPECT_EQ(billing::withdrawals::remainingAmount(methods, 5000), 1500);
  EXPECT_EQ(billing::withdrawals::remainingAmount(methods, 2000), -1500);
  EXPECT_EQ(billing::withdrawals::remainingAmount({}, 700), 700);
  EXPECT_EQ(amountsOf(billing::withdrawals::coverAmount(methods, 2500)), (std::vector<std::int64_t>{1000, 1500}));
  EXPECT_EQ(amountsOf(billing::withdrawals::coverAmount(methods, 1000)), (std::vector<std::int64_t>{1000}));
  EXPECT_EQ(amountsOf(billing::withdrawals::coverAmount(methods, 3500)), (std::vector<std::int64_t>{1000, 2000, 500}));
  EXPECT_TRUE(billing::withdrawals::coverAmount(methods, 0).empty());
}

TEST(MandatoryMethodsTest, AccountsOfData)
{
  EXPECT_EQ(billing::withdrawals::accountOfData(R"({"account":"4441+1111"})"), std::optional<std::string>("4441+1111"));
  EXPECT_EQ(billing::withdrawals::accountOfData(""), std::nullopt);
  EXPECT_EQ(billing::withdrawals::accountOfData(R"({"account":5})"), std::nullopt);
  EXPECT_EQ(billing::withdrawals::accountOfData(R"({"card":"x"})"), std::nullopt);
}

TEST(MandatoryMethodsTest, NeighboursWithOneAccountMerge)
{
  const std::vector<WithdrawalMethod> methods{
    method(1, R"({"account":"a"})", 1000),
    method(2, R"({"account":"a"})", 500),
    method(3, R"({"account":"b"})", 700),
    method(4, R"({"account":"a"})", 300),
  };
  const billing::Outcome<std::vector<WithdrawalMethod>> compressed = billing::withdrawals::compressByAccount(methods);
  ASSERT_TRUE(compressed.ok());
  EXPECT_EQ(amountsOf(*compressed.value), (std::vector<std::int64_t>{1500, 700, 300}));
  EXPECT_EQ(compressed.value->at(0).player_payment_method_id().value(), 1);
  EXPECT_EQ(compressed.value->at(0).account(), "a");
}

TEST(MandatoryMethodsTest, DataWithoutAnAccountFails)
{
  // Kept bug B17: today a 500 for such a player.
  EXPECT_FALSE(billing::withdrawals::compressByAccount({method(1, "", 1000)}).ok());
  EXPECT_FALSE(billing::withdrawals::withParsedAccounts({method(1, "not json", 1000)}).ok());
}
