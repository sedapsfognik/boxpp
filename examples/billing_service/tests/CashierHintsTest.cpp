// The cashier's numbers (today's getAdaptedTrafficStrategyHints and getHintsData, PPM:92-144, and the bounds of
// requestPaymentProvidersInfo, GE:200-262).

#include "billing/cashier/CashierHints.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/deposits/CentsValues.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/FundsValidator.hpp"
#include "generated/cpp/models/storage/PaymentProviderDataValidator.hpp"
#include "generated/cpp/models/storage/ProviderHintsDataValidator.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <gtest/gtest.h>

namespace
{

using billing::cashier::adaptedDepositHints;
using billing::cashier::cashierMinDeposit;
using billing::cashier::cashierProvider;
using billing::cashier::defaultDepositOf;
using billing::cashier::minWithdrawalOf;

std::vector<billing_api::CentsOrZero> amounts(const std::vector<std::int64_t>& values)
{
  std::vector<billing_api::CentsOrZero> typed;
  for (const std::int64_t value : values)
  {
    typed.push_back(billing::deposits::nonNegativeCents(value));
  }
  return typed;
}

std::vector<std::int64_t> raw(const std::vector<billing_api::CentsOrZero>& typed)
{
  std::vector<std::int64_t> values;
  for (const billing_api::CentsOrZero& amount : typed)
  {
    values.push_back(amount.value());
  }
  return values;
}

billing_api::CentsOrZero cents(std::int64_t value)
{
  return billing::deposits::nonNegativeCents(value);
}

billing_api::PositiveCents positive(std::int64_t value)
{
  const std::optional<billing_api::PositiveCents> made = billing_api::PositiveCents::create(value).value;
  if (!made)
  {
    boxpp::fatal("a test amount isn't positive");
  }
  return *made;
}

billing_api::PspName pspName(const std::string& name)
{
  const std::optional<billing_api::PspName> made = billing_api::PspName::create(name).value;
  if (!made)
  {
    boxpp::fatal("a test provider name isn't a PspName");
  }
  return *made;
}

Funds funds(billing_api::Currency currency, std::int64_t amount)
{
  return billing::expectValid(FundsValidator::create(Funds::Fields{
                                .money_type_id = billing_api::MoneyType::RealMoney,
                                .currency_id   = currency,
                                .amount        = positive(amount),
                              }),
                              "Funds");
}

ProviderHintsData uahHints()
{
  // Today's (18, UAH) row (MIG V1.313, V1.317, V1.318).
  return billing::expectValid(ProviderHintsDataValidator::create(ProviderHintsData::Fields{
                                .psp_id             = billing_api::PspId::PayplaceIban,
                                .currency_id        = billing_api::Currency::UAH,
                                .min_deposit        = cents(10000),
                                .max_deposit        = cents(2999900),
                                .default_deposit    = cents(100000),
                                .deposit_hints      = amounts({20000, 50000, 100000, 200000, 500000, 1000000, 2000000, 3500000}),
                                .withdrawal_steps   = amounts({10000, 20000}),
                                .max_withdrawal     = cents(2999900),
                                .default_withdrawal = cents(100000),
                                .withdrawal_hints   = amounts({20000, 50000}),
                              }),
                              "ProviderHintsData");
}

PaymentProviderData iban()
{
  return billing::expectValid(PaymentProviderDataValidator::create(PaymentProviderData::Fields{
                                .id                    = billing_api::PspId::PayplaceIban,
                                .name                  = pspName("PayplaceIban"),
                                .currency_id           = billing_api::Currency::UAH,
                                .deposit_fee_ratio     = billing_api::PspFeeRatio::create(0.05).value,
                                .deposit_fee_cents     = cents(0),
                                .withdrawal_fee_ratio  = std::nullopt,
                                .withdrawal_fee_cents  = cents(100),
                                .logo_url              = std::nullopt,
                                .exposure_rule_applies = true,
                                .active                = true,
                                .created_at            = std::chrono::system_clock::time_point{},
                                .updated_at            = std::chrono::system_clock::time_point{},
                                .archived_at           = std::nullopt,
                              }),
                              "PaymentProviderData");
}

FundsOrZero noFee()
{
  return billing::expectValid(FundsOrZeroValidator::create(FundsOrZero::Fields{
                                .money_type_id = billing_api::MoneyType::RealMoney,
                                .currency_id   = billing_api::Currency::UAH,
                                .amount        = cents(0),
                              }),
                              "FundsOrZero");
}

TEST(CashierHints, MinDepositRaisedByTheTrafficMinimum)
{
  EXPECT_EQ(cashierMinDeposit(10000, std::nullopt), 10000);
  EXPECT_EQ(cashierMinDeposit(10000, funds(billing_api::Currency::USD, 30000)), 30000);
  EXPECT_EQ(cashierMinDeposit(10000, funds(billing_api::Currency::USD, 500)), 10000);
}

TEST(CashierHints, HintsFromTheFirstAtTheMinimum)
{
  const std::vector<billing_api::CentsOrZero> hints = amounts({100, 200, 300, 400, 500});
  EXPECT_EQ(raw(adaptedDepositHints(250, hints, 2)), (std::vector<std::int64_t>{300, 400}));
  EXPECT_EQ(raw(adaptedDepositHints(250, hints, 10)), (std::vector<std::int64_t>{300, 400, 500}));
  EXPECT_EQ(raw(adaptedDepositHints(100, hints, 3)), (std::vector<std::int64_t>{100, 200, 300}));
}

TEST(CashierHints, NoHintReachesTheMinimum)
{
  // Today's bug B20, kept: the first hints, all below the minimum.
  EXPECT_EQ(raw(adaptedDepositHints(1000, amounts({100, 200, 300}), 2)), (std::vector<std::int64_t>{100, 200}));
  EXPECT_TRUE(adaptedDepositHints(1000, {}, 2).empty());
}

TEST(CashierHints, DefaultIsTheSecondHint)
{
  EXPECT_EQ(defaultDepositOf(amounts({300, 400}), 250), 400);
  EXPECT_EQ(defaultDepositOf(amounts({300}), 250), 250);
  EXPECT_EQ(defaultDepositOf({}, 250), 250);
}

TEST(CashierHints, MinWithdrawalByFinishedWithdrawals)
{
  const std::vector<billing_api::CentsOrZero> steps = amounts({100, 500, 1000});
  EXPECT_EQ(minWithdrawalOf(steps, 0), 100);
  EXPECT_EQ(minWithdrawalOf(steps, 1), 500);
  EXPECT_EQ(minWithdrawalOf(steps, 2), 1000);
  EXPECT_EQ(minWithdrawalOf(steps, 9), 1000);
  EXPECT_EQ(minWithdrawalOf({}, 3), 0);
}

TEST(CashierHints, EntryBoundsFeesAndPicks)
{
  const CashierProvider entry = cashierProvider(iban(), uahHints(), std::nullopt, 5000000, 1, noFee(), 3);
  EXPECT_EQ(entry.payment_provider(), "PayplaceIban");
  EXPECT_EQ(entry.currency_id(), billing_api::Currency::UAH);
  EXPECT_EQ(entry.min_deposit().value(), 10000);
  EXPECT_EQ(entry.max_deposit().value(), 2999900);
  EXPECT_EQ(raw(entry.deposit_hints()), (std::vector<std::int64_t>{20000, 50000, 100000}));
  EXPECT_EQ(entry.default_deposit().value(), 50000);
  EXPECT_DOUBLE_EQ(entry.deposit_fee_ratio(), 0.05);
  EXPECT_DOUBLE_EQ(entry.withdrawal_fee_ratio(), 0.0);
  EXPECT_EQ(entry.withdrawal_fee_cents().value(), 100);
  EXPECT_EQ(entry.min_withdrawal().value(), 20000);
  EXPECT_EQ(entry.max_withdrawal().value(), 2999900);
  EXPECT_FALSE(entry.deposit_promo().has_value());
}

TEST(CashierHints, DepositLimitLowersTheMaximum)
{
  const CashierProvider entry = cashierProvider(iban(), uahHints(), std::nullopt, 40000, 0, noFee(), 3);
  EXPECT_EQ(entry.min_deposit().value(), 10000);
  EXPECT_EQ(entry.max_deposit().value(), 40000);
}

TEST(CashierHints, MaximumBelowMinimumClosesDeposits)
{
  const CashierProvider entry = cashierProvider(iban(), uahHints(), std::nullopt, 5000, 0, noFee(), 3);
  EXPECT_EQ(entry.min_deposit().value(), 0);
  EXPECT_EQ(entry.max_deposit().value(), 0);
  EXPECT_EQ(entry.default_deposit().value(), 0);
  // The picks stay, as today.
  EXPECT_EQ(entry.deposit_hints().size(), 3U);
}

} // namespace
