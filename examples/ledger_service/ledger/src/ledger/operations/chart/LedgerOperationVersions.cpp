#include "ledger/operations/chart/LedgerOperationVersions.hpp"

#include "LedgerOperationRefValidator.hpp"
#include "ledger/core/ExpectValid.hpp"

namespace ledger::chart
{

LedgerOperationVersion version1() noexcept
{
  return expectValid(LedgerOperationVersion::create(1), "operation version 1");
}

LedgerOperationRef version1Of(const LedgerOperation id) noexcept
{
  return expectValid(LedgerOperationRefValidator::create({
                       .operation_id      = id,
                       .operation_version = version1(),
                     }),
                     "an operation ref");
}

} // namespace ledger::chart
