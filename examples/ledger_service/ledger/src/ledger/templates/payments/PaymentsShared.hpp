#pragma once

// What the payment templates (ledger/templates/payments.h) share: the idempotency key and links of a
// payment entry, money configs of optional amounts, and crediting a player while repaying their debt.
// Private to the module: only ledger/src/templates/payments/*.cpp include it.

#include "ledger/templates/Common.hpp"

#include <optional>
#include <string>
#include <vector>

#include <boxpp/types/UuidGeneration.hpp>

#include <initializer_list>

namespace ledger::templates::payments
{

using R = Result<JournalEntrySpec>;

// The key of a payment entry: "{transaction uuid}:{money-moving state}", the extras' state when they
// name one, else the operation's own. It always fits an IdempotencyKey (a uuid is 36 characters, a
// state at most 64, the key at most 128), so it can't fail.
template<class Extras>
IdempotencyKey idempotencyKey(const boxpp::Uuid& transactionId, const std::optional<Extras>& extras, const std::string& ownState) noexcept
{
  const std::string state = extras && extras->state() ? extras->state()->value() : ownState;
  return certain(IdempotencyKey::create(transactionId.value() + ":" + state), "payment idempotency key");
}

// The links of a payment entry: its transaction, the platform's state row and the provider's own
// transaction, each when there is one.
std::vector<JournalEntryLink>
links(const boxpp::Uuid& transactionId, const std::optional<RefId>& stateRowId, const std::optional<RefId>& providerTxId) noexcept;

// The links of a payment request's entry, with the state row its extras name.
template<class Request, class Extras>
std::vector<JournalEntryLink> links(const Request& request, const std::optional<Extras>& extras) noexcept
{
  return links(request.transaction_id(), extras ? extras->state_row_id() : std::nullopt, request.provider_tx_id());
}

// Whether an optional amount is absent or in `moneyConfig`.
bool isIn(const std::optional<Funds>& funds, const MoneyConfig& moneyConfig) noexcept;

// What the player owes on `debtAccount` (0 when nothing).
Amount debtOf(const BalanceView& v, const Account& debtAccount) noexcept;

// `amount` coming from `fromAccount`, split between the player's debt (repaid first) and available
// money.
Plan creditRepayingDebt(
  const BalanceView& v, const Account& fromAccount, const Account& debtAccount, const Account& availableAccount, const PositiveCents& amount) noexcept;

// A planner's input: each part followed by ';'.
std::string plannerInput(std::initializer_list<std::string> parts) noexcept;

} // namespace ledger::templates::payments
