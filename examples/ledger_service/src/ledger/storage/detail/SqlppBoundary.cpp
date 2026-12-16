#include "ledger/storage/detail/SqlppBoundary.hpp"

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace ledger::pg
{

bool retryable(const std::string& message) noexcept
{
  return message.find("deadlock detected") != std::string::npos || message.find("could not serialize access") != std::string::npos;
}

boxpp::StorageResult<void> guardedStatus(const std::function<boxpp::StorageResult<void>()>& work) noexcept
{
  // The value is only a carrier: what matters is whether there is a failure, from `work` or thrown.
  const boxpp::StorageResult<bool> result = guarded<bool>(
    [&work]() -> boxpp::StorageResult<bool>
    {
      const boxpp::StorageResult<void> status = work();
      return status.ok() ? boxpp::StorageResult<bool>::of(true) : boxpp::StorageResult<bool>::fail(failureOf(status));
    });
  return result.ok() ? boxpp::StorageResult<void>::of() : boxpp::StorageResult<void>::fail(failureOf(result));
}

} // namespace ledger::pg
