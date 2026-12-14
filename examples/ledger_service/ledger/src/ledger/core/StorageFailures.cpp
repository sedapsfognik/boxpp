#include "ledger/core/StorageFailures.hpp"

#include "StorageFailureValidator.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/TextForPeople.hpp"

namespace ledger
{

StorageFailure storageFailure(const StorageFault fault, const std::string& words) noexcept
{
  return expectValid(StorageFailureValidator::create({
                       .fault   = fault,
                       .message = asMessage(words.empty() ? std::string("storage failure") : words),
                     }),
                     "storage failure");
}

} // namespace ledger
