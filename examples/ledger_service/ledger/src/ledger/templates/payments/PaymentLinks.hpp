#pragma once

#include "DepositExtras.hpp"
#include "JournalEntryLink.hpp"
#include "WithdrawalExtras.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <optional>
#include <vector>

#include <boxpp/types/UuidGeneration.hpp>

namespace ledger::templates::payments
{

// The links of a payment entry: its transaction, the platform's state row and the provider's own
// transaction, each when there is one.
std::vector<JournalEntryLink>
links(const boxpp::Uuid& transactionId, const std::optional<ExternalRefId>& stateRowId, const std::optional<ExternalRefId>& providerTxId) noexcept;

// The platform's state row the extras name, if any.
std::optional<ExternalRefId> stateRowIdOf(const std::optional<DepositExtras>& extras) noexcept;
std::optional<ExternalRefId> stateRowIdOf(const std::optional<WithdrawalExtras>& extras) noexcept;

} // namespace ledger::templates::payments
