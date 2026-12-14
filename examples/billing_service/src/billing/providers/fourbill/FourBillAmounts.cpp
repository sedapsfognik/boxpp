#include "billing/providers/fourbill/FourBillAmounts.hpp"

#include "billing/money/Fees.hpp"

#include <limits>

namespace billing::providers::fourbill
{

namespace
{

std::optional<std::int64_t> sum(std::int64_t left, std::int64_t right) noexcept
{
  if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right) || (right < 0 && left < std::numeric_limits<std::int64_t>::min() - right))
  {
    return std::nullopt;
  }
  return left + right;
}

std::optional<std::int64_t> difference(std::int64_t left, std::int64_t right) noexcept
{
  if ((right < 0 && left > std::numeric_limits<std::int64_t>::max() + right) || (right > 0 && left < std::numeric_limits<std::int64_t>::min() + right))
  {
    return std::nullopt;
  }
  return left - right;
}

} // namespace

std::int64_t depositFee(const PaymentProviderData& provider, std::int64_t convertedCents) noexcept
{
  return money::providerFee(provider, convertedCents, true, true);
}

std::optional<std::int64_t> depositTotal(std::int64_t convertedCents, std::int64_t feeCents) noexcept
{
  return sum(convertedCents, feeCents);
}

std::int64_t payoutFee(const PaymentProviderData& provider, std::int64_t convertedCents) noexcept
{
  return money::providerFee(provider, convertedCents, true, true);
}

std::optional<std::int64_t> payoutTotal(std::int64_t convertedCents, std::int64_t feeCents) noexcept
{
  return difference(convertedCents, feeCents);
}

std::optional<std::int64_t> depositCredit(std::int64_t paidBaseCents, std::int64_t feeBaseCents) noexcept
{
  return difference(paidBaseCents, feeBaseCents);
}

} // namespace billing::providers::fourbill
