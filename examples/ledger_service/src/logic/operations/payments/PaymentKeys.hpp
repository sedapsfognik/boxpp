#pragma once

#include "logic/core/ProtocolTypes.hpp"

#include <string>

#include <boxpp/types/UuidGeneration.hpp>

namespace ledger::operations::payments
{

// The key of a payment entry: "{transaction uuid}:{operation}" (deposit_approved, withdrawal_paid,
// …), the same over HTTP and RabbitMQ. It always fits an IdempotencyKey (a uuid is 36 characters,
// an operation's code far less than the rest of 128), so it can't fail.
IdempotencyKey getIdempotencyKey(const boxpp::Uuid& transactionId, const std::string& operation) noexcept;

} // namespace ledger::operations::payments
