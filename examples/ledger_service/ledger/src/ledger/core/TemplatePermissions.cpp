#include "ledger/core/TemplatePermissions.hpp"

#include <algorithm>

namespace ledger
{

bool allowsFlow(const TemplateDef& templateDef, const AccountType from, const AccountType to) noexcept
{
  return std::any_of(templateDef.flows().begin(),
                     templateDef.flows().end(),
                     [from, to](const AccountFlow& flow) noexcept
                     {
                       return flow.from_type_id() == from && flow.to_type_id() == to;
                     });
}

bool allowsReason(const TemplateDef& templateDef, const UpdateBalanceReason reason) noexcept
{
  return templateDef.reasons().empty() || std::find(templateDef.reasons().begin(), templateDef.reasons().end(), reason) != templateDef.reasons().end();
}

bool allowsService(const TemplateDef& templateDef, const ServiceName& service) noexcept
{
  return templateDef.services().empty() || std::find(templateDef.services().begin(), templateDef.services().end(), service) != templateDef.services().end();
}

} // namespace ledger
