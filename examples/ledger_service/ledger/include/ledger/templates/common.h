#pragma once

// What every template builds its journal entry with: the protocol's models (Account, TransferLine,
// JournalEntryLink, JournalEntryDraft, Plan). A builder whose parts are already valid returns its
// model (an account from a PlayerId, a MoneyConfig and a RefId; a transfer of a PositiveCents; a link
// from a RefId or a uuid): it can't fail, so there is nothing to check. Only what really can fail
// returns a Result: a transfer of a computed Amount (0 or less), and the journal entry itself (spec).
// A template checks what can fail step by step and returns the first failure at once. Accounts come
// from ledger/templates/accounts.h, one builder per account type. The intended shape:
//
//   Result<JournalEntrySpec> held(const DepositHeld& request) noexcept
//   {
//     const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
//     const auto key                = made(IdempotencyKey::create(request.transaction_id().value() + ":deposit_held"));
//     if (!key.value)
//     {
//       return Result<JournalEntrySpec>::fail(key.error);
//     }
//     return spec({
//       .template_id      = JournalTemplate::DepositHeld,
//       .template_version = chart::version1(),
//       .reason_id        = UpdateBalanceReason::DepositHeld,
//       .idempotency_key  = *key.value,
//       .links            = {paymentTransactionLink(request.transaction_id())},
//       .transfers        = {transfer(providerClearingAccount(request.provider(), moneyConfig),
//                                     playerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id()),
//                                     request.funds().amount())},
//     });
//   }
//
// and a planner, deciding on the locked balances, returns
//   moves({transferIfAny(fromAccount, debtAccount, repay), transferIfAny(fromAccount, availableAccount, amount - repay)})

#include "JournalEntryLink.hpp"
#include "generated/cpp/types/GroupRef.hpp"
#include "generated/cpp/types/LinkRef.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/RefId.hpp"
#include "ledger/core/errors.h"
#include "ledger/core/types.h"
#include "ledger/templates/accounts.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/types/uuid.hpp>

#include <initializer_list>

namespace ledger::templates
{

using ledger_api::GroupRef;
using ledger_api::LinkRef;
using ledger_api::PlayerId;
using ledger_api::RefId;

// --- Money configs -------------------------------------------------------------------------------

// The money config of any Funds (Funds, FundsOrZero, FundsChange, SignedFunds), or of anything else
// with a money type and a currency (an Account, a MoneyConfig itself).
MoneyConfig moneyConfigOf(MoneyType moneyType, Currency currency) noexcept;

template<class F>
MoneyConfig moneyConfigOf(const F& funds) noexcept
{
  return moneyConfigOf(funds.money_type_id(), funds.currency_id());
}

// --- Transfers -----------------------------------------------------------------------------------

// `amount` from → to: a request's amount, already positive, so always a transfer.
TransferLine
transfer(const Account& fromAccount, const Account& toAccount, const PositiveCents& amount, const std::optional<GroupRef>& group = std::nullopt) noexcept;
// A computed `amount` from → to: refused when it is 0 or less (a transfer moves money one way, never
// nothing).
Result<TransferLine>
transfer(const Account& fromAccount, const Account& toAccount, Amount amount, const std::optional<GroupRef>& group = std::nullopt) noexcept;
// 1, the amount of a counter that is a flag (a live bonus, a player's live-bonus slot).
PositiveCents one() noexcept;

// A planner's transfer: none for 0 (the balances often leave nothing to move), refused for a
// negative amount.
Result<std::optional<TransferLine>>
transferIfAny(const Account& fromAccount, const Account& toAccount, Amount amount, const std::optional<GroupRef>& group = std::nullopt) noexcept;
// A planner's Plan: the transfers there are, and the accounts to close. The first refused transfer
// rejects the journal entry (PreconditionFailed) with its error.
Plan moves(std::initializer_list<Result<std::optional<TransferLine>>> transfers, std::vector<Account> closeAfter = {}) noexcept;

// --- Links: from the journal entry to something outside the ledger -------------------------------

// Any link: for the engine and the tests. Templates use the builders below.
JournalEntryLink link(LinkType type, const LinkRef& ref) noexcept;
// PaymentTransaction: the payment transaction (a deposit, a withdrawal), by its uuid.
JournalEntryLink paymentTransactionLink(const boxpp::Uuid& transactionId) noexcept;
// PaymentTransactionState: the platform's state row of the payment.
JournalEntryLink paymentTransactionStateLink(const RefId& stateRowId) noexcept;
// GameSession: the table (or tournament session) the chips sit on.
JournalEntryLink gameSessionLink(const RefId& tableId) noexcept;
// GameRound: a poker hand or a casino round.
JournalEntryLink gameRoundLink(const RefId& roundId) noexcept;
// Competition: the tournament.
JournalEntryLink competitionLink(const RefId& tournamentId) noexcept;
// AggregatorTx: the casino aggregator's transaction (a callback).
JournalEntryLink aggregatorTxLink(const RefId& aggregatorTxId) noexcept;
// ProviderTx: the payment provider's own transaction.
JournalEntryLink providerTxLink(const RefId& providerTxId) noexcept;
// Bonus: the casino bonus.
JournalEntryLink bonusLink(const RefId& bonusId) noexcept;
// RestoreRun: the maintenance run that restored the money.
JournalEntryLink restoreRunLink(const RefId& restoreRunId) noexcept;
// Campaign: the promotional campaign.
JournalEntryLink campaignLink(const RefId& campaignId) noexcept;
// JournalEntry: another journal entry this one acts on.
JournalEntryLink journalEntryLink(const JournalEntryId& journalEntryId) noexcept;

// --- The journal entry ---------------------------------------------------------------------------

// The journal entry a template asks for: its draft, validated, and its planner (more transfers
// decided under the locks), if any.
Result<JournalEntrySpec> spec(const JournalEntryDraft::Fields& fields, Planner planner = nullptr) noexcept;

// --- old: kept until the template modules use the builders above; then removed ------------------

// old: moneyConfigOf.
MoneyConfig moneyOf(MoneyType moneyType, Currency currency) noexcept;

// old: moneyConfigOf.
template<class F>
MoneyConfig moneyOf(const F& funds) noexcept
{
  return moneyConfigOf(funds.money_type_id(), funds.currency_id());
}

// old: account(type, ownerId, moneyConfig, AccountRef) and the <AccountType>Account builders
// (accounts.h). `ref` longer than an AccountRef is refused.
Result<Account> account(AccountType type, const OwnerId& owner, const MoneyConfig& moneyConfig, const std::string& ref = {}) noexcept;
// old: the player's <AccountType>Account builders (accounts.h).
Result<Account> playerAccount(AccountType type, const PlayerId& player, const MoneyConfig& moneyConfig, const std::string& ref = {}) noexcept;
// old: the house's, external and pool <AccountType>Account builders (accounts.h).
Result<Account> houseAccount(AccountType type, const MoneyConfig& moneyConfig, const std::string& ref = {}) noexcept;
// old: transfer(const Account&, const Account&, …).
Result<TransferLine>
transfer(const Result<Account>& from, const Result<Account>& to, Amount amount, const std::optional<GroupRef>& group = std::nullopt) noexcept;
// old: link(LinkType, const LinkRef&) and the typed link builders. An empty or over-long ref is refused.
Result<JournalEntryLink> link(LinkType type, const std::string& ref) noexcept;

// old: builders of valid parts return their model, so there is nothing to collect. Every value, or
// the first error.
template<class T>
Result<std::vector<T>> all(std::initializer_list<Result<T>> results) noexcept
{
  std::vector<T> values;
  values.reserve(results.size());
  for (const auto& r : results)
  {
    if (!r.value)
    {
      return Result<std::vector<T>>::fail(r.error);
    }
    values.push_back(*r.value);
  }
  return Result<std::vector<T>>::of(std::move(values));
}

// old: shardOf(const RefId&, shards) (accounts.h), a number. The shard as text.
std::string shardOf(const std::string& id, std::uint32_t shards) noexcept;

} // namespace ledger::templates
