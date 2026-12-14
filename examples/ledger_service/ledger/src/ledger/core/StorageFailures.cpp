#include "ledger/core/StorageFailures.hpp"

#include "StorageFailureValidator.hpp"
#include "ledger/core/Certain.hpp"
#include "ledger/core/Words.hpp"

namespace ledger
{

StorageFailure storageFailure(const StorageFault fault, const std::string& words) noexcept
{
  return certain(StorageFailureValidator::create({
                   .fault   = fault,
                   .message = message(words.empty() ? std::string("storage failure") : words),
                 }),
                 "storage failure");
}

} // namespace ledger
