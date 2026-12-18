#pragma once

#include "JournalEntryLink.hpp"
#include "logic/core/ProtocolTypes.hpp"

#include <optional>
#include <vector>

#include <boxpp/types/UuidGeneration.hpp>

namespace ledger::operations::payments
{

// The links of a payment entry: its transaction, the platform's state row and the provider's own
// transaction, each when there is one.
std::vector<JournalEntryLink>
getLinks(const boxpp::Uuid& transactionId, const std::optional<ExternalRefId>& stateRowId, const std::optional<ExternalRefId>& providerTxId) noexcept;

} // namespace ledger::operations::payments
