// The withdrawal fee and the country tax (today's BasePp::calculateFee with isDeposit false and
// calculateCountryTax, BasePp.cpp:16-104), with the providers' values of today's migrations.

#include "billing/core/ExpectValid.hpp"
#include "billing/money/Fees.hpp"
#include "generated/cpp/models/storage/CountryTaxDataValidator.hpp"
#include "generated/cpp/models/storage/PaymentProviderDataValidator.hpp"

#include <chrono>

#include <boxpp/Fatal.hpp>
#include <gtest/gtest.h>

namespace
{

billing_api::CentsOrZero centsOrZero(std::int64_t value)
{
  const std::optional<billing_api::CentsOrZero> made = billing_api::CentsOrZero::create(value).value;
  if (!made)
  {
    boxpp::fatal("test value refused");
  }
  return *made;
}

PaymentProviderData providerOf(billing_api::PspId id, std::optional<double> withdrawalRatio, std::int64_t withdrawalFixed)
{
  const std::optional<billing_api::PspName> name = billing_api::PspName::create(std::string("provider")).value;
  if (!name)
  {
    boxpp::fatal("test value refused");
  }
  const std::optional<billing_api::PspFeeRatio> ratio = withdrawalRatio ? billing_api::PspFeeRatio::create(*withdrawalRatio).value : std::nullopt;
  return billing::expectValid(PaymentProviderDataValidator::create(PaymentProviderData::Fields{
                                .id                    = id,
                                .name                  = *name,
                                .currency_id           = billing_api::Currency::USD,
                                .deposit_fee_ratio     = std::nullopt,
                                .deposit_fee_cents     = centsOrZero(0),
                                .withdrawal_fee_ratio  = ratio,
                                .withdrawal_fee_cents  = centsOrZero(withdrawalFixed),
                                .logo_url              = std::nullopt,
                                .exposure_rule_applies = true,
                                .active                = true,
                                .created_at            = std::chrono::system_clock::now(),
                                .updated_at            = std::chrono::system_clock::now(),
                              }),
                              "PaymentProviderData");
}

CountryTaxData taxOf(billing_api::TaxType type, double ratio)
{
  const std::optional<billing_api::CountryId> country = billing_api::CountryId::create(1).value;
  const std::optional<billing_api::TaxRatio> taxRatio = billing_api::TaxRatio::create(ratio).value;
  if (!country || !taxRatio)
  {
    boxpp::fatal("test value refused");
  }
  return billing::expectValid(CountryTaxDataValidator::create(CountryTaxData::Fields{
                                .country_id  = *country,
                                .currency_id = billing_api::Currency::UAH,
                                .tax_type_id = type,
                                .ratio       = *taxRatio,
                              }),
                              "CountryTaxData");
}

} // namespace

TEST(WithdrawalFeesTest, RatioIsTakenOutOfTheAmountRoundedUp)
{
  // InterKassa: 0.02 (M/V1.247): ceil(10000 − 10000 / 1.02) = ceil(196.08).
  EXPECT_EQ(billing::money::providerFee(providerOf(billing_api::PspId::InterKassa, 0.02, 0), 10000, false, true), 197);
  // A ratio of 0 and none alike charge nothing proportional.
  EXPECT_EQ(billing::money::providerFee(providerOf(billing_api::PspId::Internal, 0.0, 0), 10000, false, true), 0);
  EXPECT_EQ(billing::money::providerFee(providerOf(billing_api::PspId::Internal, std::nullopt, 0), 10000, false, true), 0);
}

TEST(WithdrawalFeesTest, FixedFeeExceptPayplay)
{
  // InternalCrypto: ratio 0 + 100 fixed (M/V1.248).
  EXPECT_EQ(billing::money::providerFee(providerOf(billing_api::PspId::InternalCrypto, 0.0, 100), 10000, false, true), 100);
  EXPECT_EQ(billing::money::providerFee(providerOf(billing_api::PspId::InterKassa, 0.02, 50), 10000, false, true), 247);
  // Payplay's network fee is already netted: its fixed fee is not added.
  EXPECT_EQ(billing::money::providerFee(providerOf(billing_api::PspId::Payplay, 0.01, 50), 10000, false, true), 100);
}

TEST(WithdrawalFeesTest, CountryTaxEachRoundedThenSummed)
{
  const std::vector<CountryTaxData> taxes{taxOf(billing_api::TaxType::PersonalIncome, 0.18), taxOf(billing_api::TaxType::MilitaryLevy, 0.015)};
  EXPECT_EQ(billing::money::countryTax(taxes, 10001, true), 1801 + 151);
  EXPECT_EQ(billing::money::countryTax(taxes, 10001, false), 1800 + 150);
  EXPECT_EQ(billing::money::countryTax({}, 10001, true), 0);
}
