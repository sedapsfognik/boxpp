#include "billing/providers/p2pay/P2PayAmounts.hpp"

#include <cmath>

namespace billing::providers::p2pay
{

std::int64_t searchAmount(std::int64_t convertedCents, std::int64_t feeCents) noexcept
{
  return static_cast<std::int64_t>(std::ceil(static_cast<double>(convertedCents) / 100.0 + static_cast<double>(feeCents) / 100.0));
}

} // namespace billing::providers::p2pay
