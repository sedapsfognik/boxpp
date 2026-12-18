#include "psps/fourbill/FourBillAmounts.hpp"

#include "logic/money/Fees.hpp"

#include <limits>

namespace billing::psps::fourbill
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

std::optional<std::int64_t> getDifference(std::int64_t left, std::int64_t right) noexcept
{
  if ((right < 0 && left > std::numeric_limits<std::int64_t>::max() + right) || (right > 0 && left < std::numeric_limits<std::int64_t>::min() + right))
  {
    return std::nullopt;
  }

  return left - right;
}

} // namespace

std::int64_t getDepositFee(const PspData& psp, std::int64_t convertedCents) noexcept
{
  return money::getPspFee(psp, convertedCents, true, true);
}

std::optional<std::int64_t> getDepositTotal(std::int64_t convertedCents, std::int64_t feeCents) noexcept
{
  return sum(convertedCents, feeCents);
}

std::int64_t getPayoutFee(const PspData& psp, std::int64_t convertedCents) noexcept
{
  return money::getPspFee(psp, convertedCents, true, true);
}

std::optional<std::int64_t> getPayoutTotal(std::int64_t convertedCents, std::int64_t feeCents) noexcept
{
  return getDifference(convertedCents, feeCents);
}

std::optional<std::int64_t> getDepositCredit(std::int64_t paidBaseCents, std::int64_t feeBaseCents) noexcept
{
  return getDifference(paidBaseCents, feeBaseCents);
}

} // namespace billing::psps::fourbill
