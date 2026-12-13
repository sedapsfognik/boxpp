#pragma once

// What every template builds its journal entry with: the protocol's models (Account, TransferLine,
// JournalEntryLink, JournalEntryDraft, Plan), each validated where it is built, so a value its model
// refuses (a ref longer than an AccountRef, an amount of 0) is the template's refusal (Invalid),
// never a bad journal entry. A template takes only its validated request: the reason, actor and
// comment come from it (a fixed reason where the request has none); the engine adds the posting
// service. The intended shape:
//
//   Result<JournalEntrySpec> held(const DepositHeld& request) noexcept
//   {
//     const MoneyConfig money = moneyOf(request.funds());
//     const auto hold         = transfer(houseAccount(AccountType::ProviderClearing, money, providerOf(request)),
//                                        playerAccount(AccountType::PlayerDepositHold, request.player_id(), money, request.transaction_id().value()),
//                                        request.funds().amount().value());
//     const auto key          = made(IdempotencyKey::create(request.transaction_id().value() + ":deposit_held"));
//     if (!hold.value || !key.value)
//     {
//       return Result<JournalEntrySpec>::fail(hold.value ? key.error : hold.error);
//     }
//     return spec({
//       .template_id      = JournalTemplate::DepositHeld,
//       .template_version = chart::version1(),
//       .reason_id        = UpdateBalanceReason::Deposit,
//       .idempotency_key  = *key.value,
//       .transfers        = {*hold.value},
//     });
//   }
//
// and a planner, deciding on the locked balances, returns
//   moves({transferIfAny(from, debt, repay), transferIfAny(from, available, amount - repay)})

#include "JournalEntryLink.hpp"
#include "generated/cpp/types/GroupRef.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "ledger/core/errors.h"
#include "ledger/core/types.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <initializer_list>

namespace ledger::templates
{

using ledger_api::GroupRef;
using ledger_api::PlayerId;

// The kind of money of any Funds (Funds, FundsOrZero, FundsChange, SignedFunds), or of anything else
// with a money type and a currency (an Account, a MoneyConfig itself).
MoneyConfig moneyOf(MoneyType moneyType, Currency currency) noexcept;

template<class F>
MoneyConfig moneyOf(const F& funds) noexcept
{
  return moneyOf(funds.money_type_id(), funds.currency_id());
}

// An account by what identifies it. `ref` is the id of the type's ref type (empty when the type
// takes none); one longer than an AccountRef is refused. The catalog checks the shape (an owner where
// the owner type has ids, a ref where the type takes one) when the journal entry is posted.
Result<Account> account(AccountType type, const OwnerId& owner, const MoneyConfig& money, const std::string& ref = {}) noexcept;
// A player's account (owner: the player).
Result<Account> playerAccount(AccountType type, const PlayerId& player, const MoneyConfig& money, const std::string& ref = {}) noexcept;
// A house, external or pool account (owner 0).
Result<Account> houseAccount(AccountType type, const MoneyConfig& money, const std::string& ref = {}) noexcept;

// `amount` from → to. 0 or a negative amount is refused (a transfer moves money one way, never
// nothing), so is an account that wasn't built.
Result<TransferLine> transfer(const Account& from, const Account& to, Amount amount, const std::optional<GroupRef>& group = std::nullopt) noexcept;
Result<TransferLine>
transfer(const Result<Account>& from, const Result<Account>& to, Amount amount, const std::optional<GroupRef>& group = std::nullopt) noexcept;

// A planner's transfer: none for 0 (the balances often leave nothing to move), refused for a
// negative amount.
Result<std::optional<TransferLine>>
transferIfAny(const Account& from, const Account& to, Amount amount, const std::optional<GroupRef>& group = std::nullopt) noexcept;
// A planner's Plan: the transfers there are, and the accounts to close. The first refused transfer
// rejects the journal entry (PreconditionFailed) with its error.
Plan moves(std::initializer_list<Result<std::optional<TransferLine>>> transfers, std::vector<Account> closeAfter = {}) noexcept;

// A link from the journal entry to something outside the ledger; an empty or over-long ref is refused.
Result<JournalEntryLink> link(LinkType type, const std::string& ref) noexcept;

// Every value, or the first error.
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

// The journal entry a template asks for: its draft, validated, and its planner (more transfers
// decided under the locks), if any.
Result<JournalEntrySpec> spec(const JournalEntryDraft::Fields& fields, Planner planner = nullptr) noexcept;

// Stable shard for a string id (FNV-1a), so the same hand always lands on the same shard.
std::string shardOf(const std::string& id, std::uint32_t shards) noexcept;

} // namespace ledger::templates
