#include "billing/money/Fees.hpp"

#include <cmath>

namespace billing::money
{

std::int64_t providerFee(const PaymentProviderData& provider, std::int64_t cents, bool isDeposit, bool roundUp) noexcept
{
  const std::optional<billing_api::PspFeeRatio>& ratio = isDeposit ? provider.deposit_fee_ratio() : provider.withdrawal_fee_ratio();
  const std::int64_t fixed                             = isDeposit ? provider.deposit_fee_cents().value() : provider.withdrawal_fee_cents().value();
  const double amount                                  = static_cast<double>(cents);
  const double ratioValue                              = ratio ? ratio->value() : 0.0;
  const double proportional  = ratioValue <= 0.0 ? 0.0 : isDeposit ? amount / (1.0 - ratioValue) - amount : std::ceil(amount - amount / (1.0 + ratioValue));
  const std::int64_t rounded = static_cast<std::int64_t>(isDeposit && !roundUp ? std::trunc(proportional) : std::ceil(proportional));
  const bool addsFixed       = provider.id() != billing_api::PspId::Payplay;
  return rounded + (addsFixed ? fixed : 0);
}

std::int64_t countryTax(const std::vector<CountryTaxData>& taxes, std::int64_t cents, bool roundUp) noexcept
{
  std::int64_t total = 0;
  for (const CountryTaxData& tax : taxes)
  {
    total += taxPart(tax, cents, roundUp);
  }
  return total;
}

std::int64_t taxPart(const CountryTaxData& tax, std::int64_t cents, bool roundUp) noexcept
{
  const double part = static_cast<double>(cents) * tax.ratio().value();
  return static_cast<std::int64_t>(roundUp ? std::ceil(part) : std::trunc(part));
}

} // namespace billing::money
