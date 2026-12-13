#include "src/glue/StorageFailureText.hpp"

#include "generated/cpp/enums/StorageFault.hpp"

namespace ledger_service
{

std::string describe(const StorageFailure& failure) noexcept
{
  return ledger_api::toStringStd(failure.fault()) + ": " + failure.message().value();
}

} // namespace ledger_service
