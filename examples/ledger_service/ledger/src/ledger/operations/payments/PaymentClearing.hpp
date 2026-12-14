#pragma once

#include "Account.hpp"
#include "MoneyConfig.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <boxpp/types/UuidGeneration.hpp>

namespace ledger::operations::payments
{

// The provider's clearing account a payment transaction books to: one of its shards, from the
// transaction uuid, so a deposit, its chargeback or refund and a withdrawal's payout of one
// transaction meet on one account, and a busy provider's payments don't queue on one row.
Account transactionClearingAccount(PaymentProvider provider, const MoneyConfig& moneyConfig, const boxpp::Uuid& transactionId) noexcept;

} // namespace ledger::operations::payments
