// The cashier's numbers (today's getAdaptedTrafficStrategyHints and getHintsData, PPM:92-144, and the bounds of
// requestPspsInfo, GE:200-262).

#include "logic/cashier/CashierHints.hpp"

#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/FundsValidator.hpp"
#include "generated/cpp/models/storage/PspDataValidator.hpp"
#include "generated/cpp/models/storage/PspHintsDataValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/deposits/CentsValues.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <gtest/gtest.h>

namespace
{

using billing::cashier::getAdaptedDepositHints;
using billing::cashier::getCashierMinDeposit;
using billing::cashier::getCashierPsp;
using billing::cashier::getDefaultDeposit;
using billing::cashier::getMinWithdrawal;

std::vector<billing_api::CentsOrZero> amounts(const std::vector<std::int64_t>& values)
{
  std::vector<billing_api::CentsOrZero> typed;
  for (const std::int64_t value : values)
  {
    typed.push_back(billing::deposits::getNonNegativeCents(value));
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

billing_api::CentsOrZero getCents(std::int64_t value)
{
  return billing::deposits::getNonNegativeCents(value);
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
  return billing::expectValid(FundsValidator::create({
                                .money_type_id = billing_api::MoneyType::RealMoney,
                                .currency_id   = currency,
                                .amount        = positive(amount),
                              }),
                              "Funds");
}

PspHintsData uahHints()
{
  // Today's (18, UAH) row (MIG V1.313, V1.317, V1.318).
  return billing::expectValid(PspHintsDataValidator::create({
                                .psp_id             = billing_api::PspId::PayplaceIban,
                                .currency_id        = billing_api::Currency::UAH,
                                .min_deposit        = getCents(10000),
                                .max_deposit        = getCents(2999900),
                                .default_deposit    = getCents(100000),
                                .deposit_hints      = amounts({20000, 50000, 100000, 200000, 500000, 1000000, 2000000, 3500000}),
                                .withdrawal_steps   = amounts({10000, 20000}),
                                .max_withdrawal     = getCents(2999900),
                                .default_withdrawal = getCents(100000),
                                .withdrawal_hints   = amounts({20000, 50000}),
                              }),
                              "PspHintsData");
}

PspData iban()
{
  return billing::expectValid(PspDataValidator::create({
                                .id                    = billing_api::PspId::PayplaceIban,
                                .name                  = pspName("PayplaceIban"),
                                .currency_id           = billing_api::Currency::UAH,
                                .deposit_fee_ratio     = billing_api::PspFeeRatio::create(0.05).value,
                                .deposit_fee_cents     = getCents(0),
                                .withdrawal_fee_ratio  = std::nullopt,
                                .withdrawal_fee_cents  = getCents(100),
                                .logo_url              = std::nullopt,
                                .exposure_rule_applies = true,
                                .active                = true,
                                .created_at            = std::chrono::system_clock::time_point{},
                                .updated_at            = std::chrono::system_clock::time_point{},
                                .archived_at           = std::nullopt,
                              }),
                              "PspData");
}

FundsOrZero noFee()
{
  return billing::expectValid(FundsOrZeroValidator::create({
                                .money_type_id = billing_api::MoneyType::RealMoney,
                                .currency_id   = billing_api::Currency::UAH,
                                .amount        = getCents(0),
                              }),
                              "FundsOrZero");
}

TEST(CashierHints, MinDepositRaisedByTheTrafficMinimum)
{
  EXPECT_EQ(getCashierMinDeposit(10000, std::nullopt), 10000);
  EXPECT_EQ(getCashierMinDeposit(10000, funds(billing_api::Currency::USD, 30000)), 30000);
  EXPECT_EQ(getCashierMinDeposit(10000, funds(billing_api::Currency::USD, 500)), 10000);
}

TEST(CashierHints, HintsFromTheFirstAtTheMinimum)
{
  const std::vector<billing_api::CentsOrZero> hints = amounts({100, 200, 300, 400, 500});
  EXPECT_EQ(raw(getAdaptedDepositHints(250, hints, 2)), (std::vector<std::int64_t>{300, 400}));
  EXPECT_EQ(raw(getAdaptedDepositHints(250, hints, 10)), (std::vector<std::int64_t>{300, 400, 500}));
  EXPECT_EQ(raw(getAdaptedDepositHints(100, hints, 3)), (std::vector<std::int64_t>{100, 200, 300}));
}

TEST(CashierHints, NoHintReachesTheMinimum)
{
  // Today's bug B20, kept: the first hints, all below the minimum.
  EXPECT_EQ(raw(getAdaptedDepositHints(1000, amounts({100, 200, 300}), 2)), (std::vector<std::int64_t>{100, 200}));
  EXPECT_TRUE(getAdaptedDepositHints(1000, {}, 2).empty());
}

TEST(CashierHints, DefaultIsTheSecondHint)
{
  EXPECT_EQ(getDefaultDeposit(amounts({300, 400}), 250), 400);
  EXPECT_EQ(getDefaultDeposit(amounts({300}), 250), 250);
  EXPECT_EQ(getDefaultDeposit({}, 250), 250);
}

TEST(CashierHints, MinWithdrawalByFinishedWithdrawals)
{
  const std::vector<billing_api::CentsOrZero> steps = amounts({100, 500, 1000});
  EXPECT_EQ(getMinWithdrawal(steps, 0), 100);
  EXPECT_EQ(getMinWithdrawal(steps, 1), 500);
  EXPECT_EQ(getMinWithdrawal(steps, 2), 1000);
  EXPECT_EQ(getMinWithdrawal(steps, 9), 1000);
  EXPECT_EQ(getMinWithdrawal({}, 3), 0);
}

TEST(CashierHints, EntryBoundsFeesAndPicks)
{
  const CashierPsp cashierPsp = getCashierPsp(iban(), uahHints(), std::nullopt, 5000000, 1, noFee(), 3);
  EXPECT_EQ(cashierPsp.psp(), "PayplaceIban");
  EXPECT_EQ(cashierPsp.currency_id(), billing_api::Currency::UAH);
  EXPECT_EQ(cashierPsp.min_deposit().value(), 10000);
  EXPECT_EQ(cashierPsp.max_deposit().value(), 2999900);
  EXPECT_EQ(raw(cashierPsp.deposit_hints()), (std::vector<std::int64_t>{20000, 50000, 100000}));
  EXPECT_EQ(cashierPsp.default_deposit().value(), 50000);
  EXPECT_DOUBLE_EQ(cashierPsp.deposit_fee_ratio(), 0.05);
  EXPECT_DOUBLE_EQ(cashierPsp.withdrawal_fee_ratio(), 0.0);
  EXPECT_EQ(cashierPsp.withdrawal_fee_cents().value(), 100);
  EXPECT_EQ(cashierPsp.min_withdrawal().value(), 20000);
  EXPECT_EQ(cashierPsp.max_withdrawal().value(), 2999900);
  EXPECT_FALSE(cashierPsp.deposit_promo().has_value());
}

TEST(CashierHints, DepositLimitLowersTheMaximum)
{
  const CashierPsp cashierPsp = getCashierPsp(iban(), uahHints(), std::nullopt, 40000, 0, noFee(), 3);
  EXPECT_EQ(cashierPsp.min_deposit().value(), 10000);
  EXPECT_EQ(cashierPsp.max_deposit().value(), 40000);
}

TEST(CashierHints, MaximumBelowMinimumClosesDeposits)
{
  const CashierPsp cashierPsp = getCashierPsp(iban(), uahHints(), std::nullopt, 5000, 0, noFee(), 3);
  EXPECT_EQ(cashierPsp.min_deposit().value(), 0);
  EXPECT_EQ(cashierPsp.max_deposit().value(), 0);
  EXPECT_EQ(cashierPsp.default_deposit().value(), 0);
  // The picks stay, as today.
  EXPECT_EQ(cashierPsp.deposit_hints().size(), 3U);
}

} // namespace
