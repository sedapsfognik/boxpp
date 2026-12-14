#pragma once

// What every operation builds its journal entry with: the protocol's models (Account, TransferLine,
// JournalEntryLink, JournalEntryDraft, Plan). A builder whose parts are already valid returns its
// model (an account from a PlayerId, a MoneyConfig and a ExternalRefId; a transfer of a PositiveCents; a link
// from a ExternalRefId or a uuid): it can't fail, so there is nothing to check. Only what really can fail
// returns a Result: a transfer of a computed Cents (0 or less), and the journal entry itself (journalEntrySpec).
// An operation checks what can fail step by step and returns the first failure at once. Accounts come
// from ledger/operations/Accounts.hpp, one builder per account type; links from
// ledger/operations/Links.hpp, transfers from ledger/operations/Transfers.hpp. The intended shape:
//
//   Result<JournalEntrySpec> held(const DepositHeld& request) noexcept
//   {
//     const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
//     const Result<IdempotencyKey> key = asResult(IdempotencyKey::create(request.transaction_id().value() + ":deposit_held"));
//     if (!key.value)
//     {
//       return Result<JournalEntrySpec>::fail(key.error);
//     }
//     return journalEntrySpec({
//       .operation_id      = LedgerOperation::DepositHeld,
//       .operation_version = chart::version1(),
//       .reason_id        = UpdateBalanceReason::DepositHeld,
//       .idempotency_key  = *key.value,
//       .links            = {paymentTransactionLink(request.transaction_id())},
//       .transfers        = {transfer(payments::transactionClearingAccount(request.provider(), moneyConfig, request.transaction_id()),
//                                     playerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id()),
//                                     request.funds().amount())},
//     });
//   }
//
// and a planner, deciding on the locked balances, returns
//   moves({transferIfAny(fromAccount, debtAccount, repay), transferIfAny(fromAccount, availableAccount, amount - repay)})

#include "JournalEntryDraft.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/Planner.hpp"
#include "ledger/core/Result.hpp"

namespace ledger::operations
{

// The journal entry an operation asks for: its draft, validated, and its planner (more transfers
// decided under the locks), if any.
Result<JournalEntrySpec> journalEntrySpec(const JournalEntryDraft::Fields& fields, Planner planner = nullptr) noexcept;

} // namespace ledger::operations
