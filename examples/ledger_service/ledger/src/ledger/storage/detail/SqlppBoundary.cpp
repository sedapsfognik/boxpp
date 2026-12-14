#include "ledger/storage/detail/SqlppBoundary.hpp"

#include "ledger/core/StorageResultAccess.hpp"

namespace ledger::pg
{

bool retryable(const std::string& message) noexcept
{
  return message.find("deadlock detected") != std::string::npos || message.find("could not serialize access") != std::string::npos ||
         message.find("lock timeout") != std::string::npos;
}

StorageStatus guardedStatus(const std::function<StorageStatus()>& work) noexcept
{
  // The value is only a carrier: what matters is whether there is a failure, from `work` or thrown.
  const StorageResult<bool> result = guarded<bool>(
    [&work]() -> StorageResult<bool>
    {
      const StorageStatus status = work();
      return status ? StorageResult<bool>::fail(*status) : StorageResult<bool>::of(true);
    });
  return result.ok() ? std::nullopt : StorageStatus(failureOf(result));
}

} // namespace ledger::pg
