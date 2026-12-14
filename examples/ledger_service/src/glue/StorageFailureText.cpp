#include "src/glue/StorageFailureText.hpp"

#include "generated/cpp/enums/StorageFault.hpp"
#include "generated/cpp/enums/StorageFaultConversions.hpp"

namespace ledger_service
{

std::string storageFailureText(const StorageFailure& failure) noexcept
{
  return ledger_api::toStringStd(failure.fault()) + ": " + failure.message().value();
}

} // namespace ledger_service
