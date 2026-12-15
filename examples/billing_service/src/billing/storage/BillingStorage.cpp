#include "billing/storage/BillingStorage.hpp"

#include <utility>

namespace billing
{

BillingStorage::BillingStorage(Lender lender) noexcept : lender_(std::move(lender))
{
}

std::optional<BillingFailure> BillingStorage::writeStatus(const std::function<std::optional<BillingFailure>(BillingTx&)>& work) const noexcept
{
  const Outcome<bool> outcome = write<bool>(
    [&work](BillingTx& tx) -> Outcome<bool>
    {
      if (const std::optional<BillingFailure> failed = work(tx))
      {
        return Outcome<bool>::fail(*failed);
      }
      return Outcome<bool>::of(true);
    });
  return outcome.failure;
}

std::optional<boxpp::PostgresConnectionGuard> BillingStorage::lend() const noexcept
{
  if (!lender_)
  {
    return std::nullopt;
  }
  return lender_();
}

} // namespace billing
