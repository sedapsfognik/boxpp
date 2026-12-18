# Requests from the withdrawal core

Shared changes the withdrawal core (src/billing/withdrawals/, the nine withdrawal handlers) needs. The code is
written as if 1 and 2 were merged; it doesn't compile without them.

## 1. Three settings for the withdrawal limits (needed: the code uses them)

- **What**: add to `protocol/spec/models/settings/BillingSettings.yaml`
  ```yaml
  withdrawal_remainder: CentsOrZero # limits.global.withdrawal.remainder: what a bonus player must leave
  withdrawal_minimum_with_bonus: CentsOrZero # limits.global.withdrawal.minimum_w_bonus: a bonus player's minimum without deposits
  mastercard_bin_regex: string # regex.mastercard_bin: a PayplaceCard payout card must match it (Boost.Regex, searched)
  ```
  and the values to `config/billing.json` (today's values from account_service's settings; the regex as is).
- **Why**: today's checkLimits reads them (BalanceController.cpp:2796-2806, 3396-3440; Settings.cpp:244, 365-366).
  Used in `billing/withdrawals/WithdrawalLimits.cpp` as `settings.withdrawalRemainder()`,
  `settings.withdrawalMinimumWithBonus()`, `settings.mastercardBinRegex()`.

## 2. `InadmissibleMethod.limit` is an amount (needed: the code uses it)

- **What**: in `protocol/spec/models/InadmissibleMethod.yaml`, `limit: Cents` instead of `limit: LimitCheckResult`.
- **Why**: today's hints answer `"limit": checkLimitsResult.m_CrossedLimit.getAmount()`, the amount of the limit
  the method crosses (WithdrawalAPI.cpp:2762-2765, 2827-2830), not a result code. `WithdrawalHintsFlow.cpp` fills it
  with the verdict's `crossed_limit()` (a `Cents`; it may be 0, e.g. a Ludoman refusal).

## 3. A late refusal of a withdrawal's hold (done: `BillingService::onRefused`, `withdrawals/RefusedHold`)

- **What**: when the ledger refuses a `WithdrawalRequest` posting (right after the commit or on a retry of boxpp's
  outbox) whose payment's latest row is still `WithdrawalRequestedByPlayer`, append
  `WithdrawalRequestedByPlayerFailed` to that uuid (its response the ledger's reason), in the refusal's
  transaction. `withdrawals::settleRequest` answers the request's refusal from that row.
- **Why**: the request answers "accepted" when the ledger is unavailable and its hold waits in the outbox. If the
  ledger later refuses it (the player spent the money meanwhile), nothing is held but the withdrawal still waits
  for approval and a PRM could pay it out.

## 4. A code for "X-Real-Ip is empty" (optional)

- **What**: a way to send today's code 24 (`SignUpErrorCode::EmptyXRealIp`): e.g. `EmptyXRealIp` in an enum
  `ServiceErrors.hpp` can name, or a `badRequest(std::string code, text)` overload.
- **Why**: approvals without the approver's IP answer 400 code 24 today (WithdrawalAPI.cpp:908-912, 1043, 1693);
  billing's codes travel by name and neither DepositErrorCode nor WithdrawalErrorCode has it, so
  `withdrawals/RealIpRule.cpp` sends no code (marked TODO(billing)).

## 5. accountService (TODO(account_service) in the code)

- Its limit check (`checkLimits` of its API, `clients/AccountServiceApi.yaml`) must log the player out on a Ludoman
  hit or a failed Ludoman check, as today's (BalanceController.cpp:3149-3170), the read-only hints included.
- The decline e-mail (template `WithdrawalDecline`, `{uuid, amount, comment}`) is account_service's: send it on
  billing's `PaymentTransactionRecorded` event of a `WithdrawalDeclinedByPrm` row (the comment is the row's
  response: the plain comment, or the review envelope's latest entry text for a Risk Manager reject).
- `BillingPlayerProfile.is_bonus_player` must be today's `getAllReceivedSignUpBonuses(player) > 0` (the mandatory
  remainder applies to those players), and `kyc` today's `KycAidClient::getPlayerPersonalData` (Payplace payouts).

## 6. New models in my area (FYI, no action)

`protocol/spec/models/withdrawals/`: `ReviewComment`, `WithdrawalLimitVerdict`, `GlobalWindowUsage`,
`GlobalAllowance`. `scripts/check-spec.sh` passes with them.

## 7. Contracts the core keeps with the providers (FYI)

- `finalizeWithdrawalApproval` sends the `BalanceUpdated` after a payout for every provider but 4bill (13, 17),
  whose integrations send their own (docs/requests/fourbill.md §3); InsideEx and Payplay rely on the core's
  (docs/requests/insideex-payplay.md §2).
- Internal and InternalCrypto go to `approveWithdrawalByPrm(tx, context)`, every other provider (Test included) to
  `requestWithdrawal(tx, context)`; the context's `fail_*` flags come from the approval's body.
- The approval row (11) carries the latest row's amount and fee (V2, Risk Manager) or no fee (legacy), as today.
- `context.request()` is the request the first row keeps (`withdrawals::requestOfRow`): the model's JSON, or
  today's raw-body form for withdrawals migrated in flight. Payplace's card holder and document id are already
  replaced by KYC's in it; 4bill's pix substitution is the 4bill payout's own.
