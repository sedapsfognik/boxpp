#pragma once

#include "TemplateDef.hpp"
#include "ledger/core/ProtocolTypes.hpp"

namespace ledger
{

// What a template allows: a transfer between two account types (`flows`), a reason (`reasons`,
// empty: any), a posting service (`services`, empty: any).
bool allowsFlow(const TemplateDef& templateDef, AccountType from, AccountType to) noexcept;
bool allowsReason(const TemplateDef& templateDef, UpdateBalanceReason reason) noexcept;
bool allowsService(const TemplateDef& templateDef, const ServiceName& service) noexcept;

} // namespace ledger
