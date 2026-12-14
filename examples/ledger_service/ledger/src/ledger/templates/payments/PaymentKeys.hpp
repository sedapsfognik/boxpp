#pragma once

#include "DepositExtras.hpp"
#include "WithdrawalExtras.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <optional>
#include <string>

#include <boxpp/types/UuidGeneration.hpp>

namespace ledger::templates::payments
{

// The key of a payment entry: "{transaction uuid}:{money-moving state}", the extras' state when they
// name one, else the operation's own. It always fits an IdempotencyKey (a uuid is 36 characters, a
// state at most 64, the key at most 128), so it can't fail.
IdempotencyKey idempotencyKey(const boxpp::Uuid& transactionId, const std::optional<DepositExtras>& extras, const std::string& ownState) noexcept;
IdempotencyKey idempotencyKey(const boxpp::Uuid& transactionId, const std::optional<WithdrawalExtras>& extras, const std::string& ownState) noexcept;

} // namespace ledger::templates::payments
