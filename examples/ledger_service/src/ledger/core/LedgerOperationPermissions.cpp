#include "ledger/core/LedgerOperationPermissions.hpp"

#include <algorithm>

namespace ledger
{

bool allowsFlow(const LedgerOperationDef& operationDef, const AccountType from, const AccountType to) noexcept
{
  return std::any_of(operationDef.flows().begin(),
                     operationDef.flows().end(),
                     [from, to](const AccountFlow& flow) noexcept
                     {
                       return flow.from_type_id() == from && flow.to_type_id() == to;
                     });
}

bool allowsReason(const LedgerOperationDef& operationDef, const UpdateBalanceReason reason) noexcept
{
  return operationDef.reasons().empty() || std::find(operationDef.reasons().begin(), operationDef.reasons().end(), reason) != operationDef.reasons().end();
}

bool allowsService(const LedgerOperationDef& operationDef, const ServiceName& service) noexcept
{
  return operationDef.services().empty() || std::find(operationDef.services().begin(), operationDef.services().end(), service) != operationDef.services().end();
}

} // namespace ledger
