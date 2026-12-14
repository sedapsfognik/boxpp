#pragma once

#include "LedgerOperationDef.hpp"
#include "ledger/core/ProtocolTypes.hpp"

namespace ledger
{

// What an operation allows: a transfer between two account types (`flows`), a reason (`reasons`,
// empty: any), a posting service (`services`, empty: any).
bool allowsFlow(const LedgerOperationDef& operationDef, AccountType from, AccountType to) noexcept;
bool allowsReason(const LedgerOperationDef& operationDef, UpdateBalanceReason reason) noexcept;
bool allowsService(const LedgerOperationDef& operationDef, const ServiceName& service) noexcept;

} // namespace ledger
