# Payments

[← Operations](README.md)

Money between players and payment providers: deposits come **from** a provider's clearing account,
withdrawals go **to** it. Every payment names its **transaction** (a uuid); the transaction plus the
payment's state is the idempotency key, so the same webhook, or the same deposit arriving over HTTP
and RabbitMQ, is one entry.

A provider has 64 clearing accounts, one per shard: a payment uses
`psp_clearing · <provider>:<shard>`, the shard chosen from its `transaction_id`, so everything that
happens to one transaction meets on one account and a busy provider's payments don't queue on one
row ([shards](../2-catalogue.md#account-ref-types)). The sum of the 64 is what the provider owes us
(negative) or we owe it (positive). `psp_clearing(provider)` below is the transaction's shard.

```
            deposit approved ─────────────────────────────┐
 provider ─ deposit held ──▶ deposit hold ─ released ──▶  ├─▶ debt first ─▶ available
 clearing ◀─ refunded ─────────┘                          │
    ▲  ◀──── charged back ◀── available, then debt ◀──────┘
    │
    └──── paid ◀── pending withdrawal ◀── requested ◀── available
                    │  └── returned ──▶ available
                    └── withheld ──▶ withheld ── confiscated ──▶ house_confiscation
```

- [DepositApproved](#depositapproved--post-depositapprove) · [DepositHeld](#depositheld--post-deposithold) · [DepositReleased](#depositreleased--post-depositrelease) · [DepositRefunded](#depositrefunded--post-depositrefund) · [DepositChargedBack](#depositchargedback--post-depositcharge_back)
- [WithdrawalRequested](#withdrawalrequested--post-withdrawalrequest) · [WithdrawalPaid](#withdrawalpaid--post-withdrawalpay) · [WithdrawalReturned](#withdrawalreturned--post-withdrawalreturn) · [WithdrawalWithheld](#withdrawalwithheld--post-withdrawalwithhold)
- [FundsConfiscated](#fundsconfiscated--post-fundsconfiscate) · [DebtWrittenOff](#debtwrittenoff--post-debtwrite_off)

Every payment entry links its transaction (`PaymentTransaction`), the provider's own id
(`ProviderTx`) when the request carries `provider_tx_id`, and the platform's payment state row
(`PaymentTransactionState`) when it carries `state_row_id`. Payments take a `Payment`
([request shapes](README.md#request-shapes)) unless said otherwise.

---

## DepositApproved — `POST /deposit/approve`

The provider approved a deposit. If the player owes the house (after a chargeback or a casino
rollback), the deposit **repays the debt first**; only the rest becomes available.

| | |
| --- | --- |
| Operation | `1 DepositApproved` |
| Reason | `5 DepositApproveByPp`, fixed |
| Idempotency key | `<transaction_id>:deposit_approved` |
| Allowed flows | `psp_clearing → player_debt` · `psp_clearing → player_available` · `house_psp_fee_expense → psp_clearing` |
| Also on RabbitMQ | event `deposit_approved` on `payments.events` ([the API](../4-api.md#rabbitmq)) |

**Request:** `Payment` + `house_absorbed_fee` (optional `Funds`, same money config). Over RabbitMQ
also `"event": "deposit_approved"`.

**Rules** — on the locked balances:

1. `repay = min(amount, what the player owes)`: `psp_clearing(provider) → player_debt`.
2. `amount − repay`: `psp_clearing(provider) → player_available`.
3. Only the transfers that move something are written: no debt, one transfer.

4. With `house_absorbed_fee` (the provider's fee the house pays, in the deposit's money config):
   that much `house_psp_fee_expense(provider) → psp_clearing(provider)`. The player still gets the
   whole amount; the provider owes us the amount minus its fee.

**Example — a first deposit.** Alice deposits €100 through Skrill.

<!-- example:deposit-approve -->

`POST /deposit/approve`

```json
[
  {"player_id": 101, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 10000}, "provider": 1, "transaction_id": "00000000-0000-4000-8000-000000000001"}
]
```

**207** — receipt: `1 Posted`, journal entry **1**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **1** | 1 DepositApproved | 5 DepositApproveByPp | `00000000-0000-4000-8000-000000000001:deposit_approved` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 1 | 1 payment_transaction | 00000000-0000-4000-8000-000000000001 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 1 | #3 psp_clearing · Skrill:0 | #1 player_available · p101 | 10000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 1 | 1 | #3 psp_clearing · Skrill:0 | 1 | -10000 | -10000 |
| 2 | 1 | #1 player_available · p101 | 1 | +10000 | 10000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | new → 10000 | 1 | Open |
| #2 player_debt · p101 | EUR | new, 0 | 0 | Open |
| #3 psp_clearing · Skrill:0 | EUR | new → -10000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 10000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -10000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "Skrill:0",
        "status_id": 1,
        "type_id": 70
      }
    ],
    "journal_entry_id": 1,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — the same webhook again.** Nothing is written; the receipt names the first entry.

<!-- example:deposit-approve-again -->

`POST /deposit/approve`

```json
[
  {"player_id": 101, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 10000}, "provider": 1, "transaction_id": "00000000-0000-4000-8000-000000000001"}
]
```

**207** — receipt: `2 AlreadyPosted`, journal entry **1**

**Rows written**

_No rows written._

<details><summary>The full response</summary>

```json
[
  {
    "balances": [],
    "journal_entry_id": 1,
    "result": 2
  }
]
```

</details>

<!-- /example -->

**Example — a deposit repays a debt.** Bob owes €70 after a [chargeback](#depositchargedback--post-depositcharge_back);
his next €100 deposit repays the €70 and leaves him €30.

**Example — the house absorbs the provider's fee.** Carol deposits €100 through Skrill, whose €2 fee
the house pays. The request also names Skrill's own transaction and the platform's state row: both
become links.

<!-- example:deposit-approve-fee -->

`POST /deposit/approve`

```json
[
  {"player_id": 103, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 10000}, "provider": 1, "transaction_id": "00000000-0000-4000-8000-000000000004", "house_absorbed_fee": {"money_type_id": 1, "currency_id": 978, "amount": 200}, "provider_tx_id": "skrill-55012", "state_row_id": "pay-state-9001"}
]
```

**207** — receipt: `1 Posted`, journal entry **6**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **6** | 1 DepositApproved | 5 DepositApproveByPp | `00000000-0000-4000-8000-000000000004:deposit_approved` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 6 | 1 payment_transaction | 00000000-0000-4000-8000-000000000004 |
| 6 | 2 payment_transaction_state | pay-state-9001 |
| 6 | 7 provider_tx | skrill-55012 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 6 | #12 house_psp_fee_expense · Skrill:63 | #13 psp_clearing · Skrill:63 | 200 |
| 7 | #13 psp_clearing · Skrill:63 | #10 player_available · p103 | 10000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 11 | 6 | #12 house_psp_fee_expense · Skrill:63 | 1 | -200 | -200 |
| 12 | 6 | #13 psp_clearing · Skrill:63 | 1 | +200 | 200 |
| 13 | 7 | #13 psp_clearing · Skrill:63 | 2 | -10000 | -9800 |
| 14 | 7 | #10 player_available · p103 | 1 | +10000 | 10000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #10 player_available · p103 | EUR | new → 10000 | 1 | Open |
| #11 player_debt · p103 | EUR | new, 0 | 0 | Open |
| #12 house_psp_fee_expense · Skrill:63 | EUR | new → -200 | 1 | Open |
| #13 psp_clearing · Skrill:63 | EUR | new → -9800 | 2 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 10000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 103,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -200,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "Skrill:63",
        "status_id": 1,
        "type_id": 55
      },
      {
        "balance": -9800,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "Skrill:63",
        "status_id": 1,
        "type_id": 70
      }
    ],
    "journal_entry_id": 6,
    "result": 1
  }
]
```

</details>

<!-- /example -->

<!-- example:deposit-approve-debt -->

`POST /deposit/approve`

```json
[
  {"player_id": 102, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 10000}, "provider": 3, "transaction_id": "00000000-0000-4000-8000-000000000008"}
]
```

**207** — receipt: `1 Posted`, journal entry **16**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **16** | 1 DepositApproved | 5 DepositApproveByPp | `00000000-0000-4000-8000-000000000008:deposit_approved` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 16 | 1 payment_transaction | 00000000-0000-4000-8000-000000000008 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 20 | #20 psp_clearing · Neteller:11 | #7 player_debt · p102 | 7000 |
| 21 | #20 psp_clearing · Neteller:11 | #6 player_available · p102 | 3000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 39 | 20 | #20 psp_clearing · Neteller:11 | 1 | -7000 | -7000 |
| 40 | 20 | #7 player_debt · p102 | 2 | +7000 | 0 |
| 41 | 21 | #20 psp_clearing · Neteller:11 | 2 | -3000 | -10000 |
| 42 | 21 | #6 player_available · p102 | 4 | +3000 | 3000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #6 player_available · p102 | EUR | 0 → 3000 | 3 → 4 | Open |
| #7 player_debt · p102 | EUR | -7000 → 0 | 1 → 2 | Open |
| #20 psp_clearing · Neteller:11 | EUR | new → -10000 | 2 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 3000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "",
        "status_id": 1,
        "type_id": 9
      },
      {
        "balance": -10000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "Neteller:11",
        "status_id": 1,
        "type_id": 70
      }
    ],
    "journal_entry_id": 16,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## DepositHeld — `POST /deposit/hold`

The provider approved a deposit but PRM (payments risk management) holds it for review. The money
waits in a hold of its own, one per transaction, until it is [released](#depositreleased--post-depositrelease)
or [refunded](#depositrefunded--post-depositrefund). The player can't spend it meanwhile.

| | |
| --- | --- |
| Operation | `2 DepositHeld` |
| Reason | `102 DepositHeld`, fixed |
| Idempotency key | `<transaction_id>:deposit_held` |
| Allowed flows | `psp_clearing → player_deposit_hold` |

**Request:** `Payment`.

**Rules:** `amount`: `psp_clearing(provider) → player_deposit_hold(transaction)`.

<!-- example:deposit-hold -->

`POST /deposit/hold`

```json
[
  {"player_id": 102, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 10000}, "provider": 3, "transaction_id": "00000000-0000-4000-8000-000000000002"}
]
```

**207** — receipt: `1 Posted`, journal entry **2**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **2** | 2 DepositHeld | 102 DepositHeld | `00000000-0000-4000-8000-000000000002:deposit_held` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 2 | 1 payment_transaction | 00000000-0000-4000-8000-000000000002 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 2 | #5 psp_clearing · Neteller:25 | #4 player_deposit_hold · p102 · 00000000-0000-4000-8000-000000000002 | 10000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 3 | 2 | #5 psp_clearing · Neteller:25 | 1 | -10000 | -10000 |
| 4 | 2 | #4 player_deposit_hold · p102 · 00000000-0000-4000-8000-000000000002 | 1 | +10000 | 10000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #4 player_deposit_hold · p102 · 00000000-0000-4000-8000-000000000002 | EUR | new → 10000 | 1 | Open |
| #5 psp_clearing · Neteller:25 | EUR | new → -10000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 10000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "00000000-0000-4000-8000-000000000002",
        "status_id": 1,
        "type_id": 6
      },
      {
        "balance": -10000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "Neteller:25",
        "status_id": 1,
        "type_id": 70
      }
    ],
    "journal_entry_id": 2,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## DepositReleased — `POST /deposit/release`

PRM cleared a held deposit: the **whole hold** goes to the player, repaying debt first, and the hold
closes.

| | |
| --- | --- |
| Operation | `3 DepositReleased` |
| Reason | `103 DepositReleased`, fixed |
| Idempotency key | `<transaction_id>:deposit_released` |
| Allowed flows | `player_deposit_hold → player_debt` · `player_deposit_hold → player_available` |

**Request:** `PaymentHold` — no amount: whatever the hold holds moves.

**Rules** — on the locked balances:

1. `held` = the hold's balance; `repay = min(held, debt)`: `player_deposit_hold → player_debt`.
2. `held − repay`: `player_deposit_hold → player_available`.
3. The hold closes.

**Refused when** nothing is held (`PreconditionFailed`, "nothing held for …") — a hold already
released or refunded included, since a closed hold holds 0.

<!-- example:deposit-release -->

`POST /deposit/release`

```json
[
  {"player_id": 102, "money_config": {"money_type_id": 1, "currency_id": 978}, "provider": 3, "transaction_id": "00000000-0000-4000-8000-000000000002"}
]
```

**207** — receipt: `1 Posted`, journal entry **3**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **3** | 3 DepositReleased | 103 DepositReleased | `00000000-0000-4000-8000-000000000002:deposit_released` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 3 | 1 payment_transaction | 00000000-0000-4000-8000-000000000002 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 3 | #4 player_deposit_hold · p102 · 00000000-0000-4000-8000-000000000002 | #6 player_available · p102 | 10000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 5 | 3 | #4 player_deposit_hold · p102 · 00000000-0000-4000-8000-000000000002 | 2 | -10000 | 0 |
| 6 | 3 | #6 player_available · p102 | 1 | +10000 | 10000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #4 player_deposit_hold · p102 · 00000000-0000-4000-8000-000000000002 | EUR | 10000 → 0 | 1 → 2 | Open → **Closed** |
| #6 player_available · p102 | EUR | new → 10000 | 1 | Open |
| #7 player_debt · p102 | EUR | new, 0 | 0 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 10000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "00000000-0000-4000-8000-000000000002",
        "status_id": 2,
        "type_id": 6
      }
    ],
    "journal_entry_id": 3,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## DepositRefunded — `POST /deposit/refund`

PRM refused a held deposit: the whole hold goes back to the payer through the provider, and the
hold closes.

| | |
| --- | --- |
| Operation | `4 DepositRefunded` |
| Reason | the caller's: `80 DepositRefundedByPrmPersonMismatch`, `81 DepositRefundedByPrmNonVerifiedCard` or `82 DepositRefundedByPrmNonVerifiedAccount` |
| Idempotency key | `<transaction_id>:deposit_refunded` |
| Allowed flows | `player_deposit_hold → psp_clearing` |

**Request:** `PaymentHold` + `reason_id`.

**Rules:** the hold's whole balance: `player_deposit_hold → psp_clearing(provider)`; the hold
closes.

**Refused when** nothing is held, a hold already released or refunded included (`PreconditionFailed`).

**Example.** Carol's €30 deposit was held (an earlier step, not shown); PRM refunds it.

<!-- example:deposit-refund -->

`POST /deposit/refund`

```json
[
  {"player_id": 103, "money_config": {"money_type_id": 1, "currency_id": 978}, "provider": 1, "transaction_id": "00000000-0000-4000-8000-000000000003", "reason_id": 81}
]
```

**207** — receipt: `1 Posted`, journal entry **5**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **5** | 4 DepositRefunded | 81 DepositRefundedByPrmNonVerifiedCard | `00000000-0000-4000-8000-000000000003:deposit_refunded` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 5 | 1 payment_transaction | 00000000-0000-4000-8000-000000000003 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 5 | #8 player_deposit_hold · p103 · 00000000-0000-4000-8000-000000000003 | #9 psp_clearing · Skrill:38 | 3000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 9 | 5 | #8 player_deposit_hold · p103 · 00000000-0000-4000-8000-000000000003 | 2 | -3000 | 0 |
| 10 | 5 | #9 psp_clearing · Skrill:38 | 2 | +3000 | 0 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #8 player_deposit_hold · p103 · 00000000-0000-4000-8000-000000000003 | EUR | 3000 → 0 | 1 → 2 | Open → **Closed** |
| #9 psp_clearing · Skrill:38 | EUR | -3000 → 0 | 1 → 2 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 103,
        "ref": "00000000-0000-4000-8000-000000000003",
        "status_id": 2,
        "type_id": 6
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "Skrill:38",
        "status_id": 1,
        "type_id": 70
      }
    ],
    "journal_entry_id": 5,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## DepositChargedBack — `POST /deposit/charge_back`

The payer reversed a deposit at the bank. The provider takes the money back: as much as the player
still has comes from available, **the rest becomes the player's debt**, which the next deposits
repay.

| | |
| --- | --- |
| Operation | `10 DepositChargedBack` |
| Reason | `105 DepositChargedBack`, fixed |
| Idempotency key | `<transaction_id>:chargeback:<provider_status>` |
| Allowed flows | `player_available → psp_clearing` · `player_debt → psp_clearing` |

**Request:** `Payment` + `provider_status` (`ExternalRefId`: the provider's chargeback status; a
second chargeback of the same transaction needs another status).

**Rules** — on the locked balances:

1. `fromAvailable = min(amount, what available holds)`: `player_available → psp_clearing`.
2. `amount − fromAvailable`: `player_debt → psp_clearing` (debt goes negative).

**Example.** Bob deposited €100 (released from a hold), then sent €70 to Carol. His bank charges the
€100 back: €30 comes from available, €70 becomes debt.

<!-- example:deposit-charge-back -->

`POST /deposit/charge_back`

```json
[
  {"player_id": 102, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 10000}, "provider": 3, "transaction_id": "00000000-0000-4000-8000-000000000002", "provider_status": "chargeback-1"}
]
```

**207** — receipt: `1 Posted`, journal entry **15**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **15** | 10 DepositChargedBack | 105 DepositChargedBack | `00000000-0000-4000-8000-000000000002:chargeback:chargeback-1` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 15 | 1 payment_transaction | 00000000-0000-4000-8000-000000000002 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 18 | #6 player_available · p102 | #5 psp_clearing · Neteller:25 | 3000 |
| 19 | #7 player_debt · p102 | #5 psp_clearing · Neteller:25 | 7000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 35 | 18 | #6 player_available · p102 | 3 | -3000 | 0 |
| 36 | 18 | #5 psp_clearing · Neteller:25 | 2 | +3000 | -7000 |
| 37 | 19 | #7 player_debt · p102 | 1 | -7000 | -7000 |
| 38 | 19 | #5 psp_clearing · Neteller:25 | 3 | +7000 | 0 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #5 psp_clearing · Neteller:25 | EUR | -10000 → 0 | 1 → 3 | Open |
| #6 player_available · p102 | EUR | 3000 → 0 | 2 → 3 | Open |
| #7 player_debt · p102 | EUR | 0 → -7000 | 0 → 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -7000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "",
        "status_id": 1,
        "type_id": 9
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "Neteller:25",
        "status_id": 1,
        "type_id": 70
      }
    ],
    "journal_entry_id": 15,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## WithdrawalRequested — `POST /withdrawal/request`

The player asked to withdraw. The amount (including any fee and tax the payout will keep) leaves
available for pending withdrawal, so it can't be spent while the provider pays.

| | |
| --- | --- |
| Operation | `5 WithdrawalRequested` |
| Reason | `41 WithdrawalRequestByPlayer`, fixed |
| Idempotency key | `<transaction_id>:withdrawal_requested` |
| Allowed flows | `player_available → player_pending_withdrawal` · `player_available → house_bonus_forfeit` |

**Request:** `Payment` + `bonus_forfeiture` (optional `Funds`: winnings of an old casino bonus the
player agreed to give up in order to withdraw; same money config as `funds`).

**Rules:**

1. `amount`: `player_available → player_pending_withdrawal`.
2. With `bonus_forfeiture`: that much `player_available → house_bonus_forfeit`, in the same entry.

All of a player's open withdrawals in one money config share one `player_pending_withdrawal`
account; each withdrawal is told apart by its transaction link. The latest request is the player's
[withdrawal revision](../4-api.md#get-playersplayer_idwithdrawal_revision).

**Refused when** available can't pay it (`InsufficientFunds`).

<!-- example:withdrawal-request -->

`POST /withdrawal/request`

```json
[
  {"player_id": 101, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 4000}, "provider": 1, "transaction_id": "00000000-0000-4000-8000-000000000005"}
]
```

**207** — receipt: `1 Posted`, journal entry **7**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **7** | 5 WithdrawalRequested | 41 WithdrawalRequestByPlayer | `00000000-0000-4000-8000-000000000005:withdrawal_requested` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 7 | 1 payment_transaction | 00000000-0000-4000-8000-000000000005 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 8 | #1 player_available · p101 | #14 player_pending_withdrawal · p101 | 4000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 15 | 8 | #1 player_available · p101 | 2 | -4000 | 6000 |
| 16 | 8 | #14 player_pending_withdrawal · p101 | 1 | +4000 | 4000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 10000 → 6000 | 1 → 2 | Open |
| #14 player_pending_withdrawal · p101 | EUR | new → 4000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 6000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 4000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 4
      }
    ],
    "journal_entry_id": 7,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## WithdrawalPaid — `POST /withdrawal/pay`

The provider paid the withdrawal out. The money leaves pending for the provider's clearing account;
a fee the house keeps goes to fee income.

| | |
| --- | --- |
| Operation | `6 WithdrawalPaid` |
| Reason | `44 WithdrawalApproveByPp`, fixed |
| Idempotency key | `<transaction_id>:withdrawal_paid` |
| Allowed flows | `player_pending_withdrawal → psp_clearing` · `player_pending_withdrawal → house_fee_income` · `player_pending_withdrawal → tax_payable` |
| Also on RabbitMQ | event `withdrawal_paid` on `payments.events` |

**Request:** `Payment` + `fee_to_house` (optional `Funds`, the part the house keeps), `tax` (optional
`Funds`, the part withheld for a tax authority) and `tax_country` (`CountryCode`, required with a
tax), both amounts in the funds' money config. Over RabbitMQ also `"event": "withdrawal_paid"`.

**Rules:**

1. `amount − fee − tax`: `player_pending_withdrawal → psp_clearing(provider)`.
2. `fee`: `player_pending_withdrawal → house_fee_income`.
3. `tax`: `player_pending_withdrawal → tax_payable(tax_country)`.

**Refused when** the fee plus the tax isn't below the amount, either is in another money config, or
a tax has no country (`Invalid`); pending doesn't hold the amount (`InsufficientFunds`).

**Example.** Alice's €40 withdrawal is paid; the house keeps €1.50 and €1 is withheld as Brazilian
tax: Skrill gets €37.50.

<!-- example:withdrawal-pay -->

`POST /withdrawal/pay`

```json
[
  {"player_id": 101, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 4000}, "provider": 1, "transaction_id": "00000000-0000-4000-8000-000000000005", "fee_to_house": {"money_type_id": 1, "currency_id": 978, "amount": 150}, "tax": {"money_type_id": 1, "currency_id": 978, "amount": 100}, "tax_country": "BR"}
]
```

**207** — receipt: `1 Posted`, journal entry **8**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **8** | 6 WithdrawalPaid | 44 WithdrawalApproveByPp | `00000000-0000-4000-8000-000000000005:withdrawal_paid` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 8 | 1 payment_transaction | 00000000-0000-4000-8000-000000000005 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 9 | #14 player_pending_withdrawal · p101 | #16 psp_clearing · Skrill:12 | 3750 |
| 10 | #14 player_pending_withdrawal · p101 | #15 house_fee_income · shard 25 | 150 |
| 11 | #14 player_pending_withdrawal · p101 | #17 tax_payable · BR:25 | 100 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 17 | 9 | #14 player_pending_withdrawal · p101 | 2 | -3750 | 250 |
| 18 | 9 | #16 psp_clearing · Skrill:12 | 1 | +3750 | 3750 |
| 19 | 10 | #14 player_pending_withdrawal · p101 | 3 | -150 | 100 |
| 20 | 10 | #15 house_fee_income · shard 25 | 1 | +150 | 150 |
| 21 | 11 | #14 player_pending_withdrawal · p101 | 4 | -100 | 0 |
| 22 | 11 | #17 tax_payable · BR:25 | 1 | +100 | 100 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #14 player_pending_withdrawal · p101 | EUR | 4000 → 0 | 1 → 4 | Open |
| #15 house_fee_income · shard 25 | EUR | new → 150 | 1 | Open |
| #16 psp_clearing · Skrill:12 | EUR | new → 3750 | 1 | Open |
| #17 tax_payable · BR:25 | EUR | new → 100 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 4
      },
      {
        "balance": 150,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "25",
        "status_id": 1,
        "type_id": 41
      },
      {
        "balance": 3750,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "Skrill:12",
        "status_id": 1,
        "type_id": 70
      },
      {
        "balance": 100,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "BR:25",
        "status_id": 1,
        "type_id": 72
      }
    ],
    "journal_entry_id": 8,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## WithdrawalReturned — `POST /withdrawal/return`

A withdrawal that won't be paid goes back to available: the player or staff cancelled it, the
provider declined it, a conversion failed.

| | |
| --- | --- |
| Operation | `7 WithdrawalReturned` |
| Reason | the caller's: `9 WithdrawalCancelByPlayer`, `27 WithdrawalWebhookDeclineByPp`, `31`, `32`, `43`, `45`, `55 WithdrawalCancelByPrm`, `92 WithdrawalCancelByRiskManager` |
| Idempotency key | `<transaction_id>:withdrawal_returned` |
| Allowed flows | `player_pending_withdrawal → player_available` |

**Request:** `Payment` + `reason_id`.

**Rules:** `amount`: `player_pending_withdrawal → player_available`.

**Example.** Alice requested €10 more (an earlier step, not shown) and cancels it.

<!-- example:withdrawal-return -->

`POST /withdrawal/return`

```json
[
  {"player_id": 101, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 1000}, "provider": 1, "transaction_id": "00000000-0000-4000-8000-000000000006", "reason_id": 9}
]
```

**207** — receipt: `1 Posted`, journal entry **10**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **10** | 7 WithdrawalReturned | 9 WithdrawalCancelByPlayer | `00000000-0000-4000-8000-000000000006:withdrawal_returned` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 10 | 1 payment_transaction | 00000000-0000-4000-8000-000000000006 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 13 | #14 player_pending_withdrawal · p101 | #1 player_available · p101 | 1000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 25 | 13 | #14 player_pending_withdrawal · p101 | 6 | -1000 | 0 |
| 26 | 13 | #1 player_available · p101 | 4 | +1000 | 6000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 5000 → 6000 | 3 → 4 | Open |
| #14 player_pending_withdrawal · p101 | EUR | 1000 → 0 | 5 → 6 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 6000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 4
      }
    ],
    "journal_entry_id": 10,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## WithdrawalWithheld — `POST /withdrawal/withhold`

PRM or risk declined a withdrawal. The money is still the player's but neither playable nor
withdrawable: it leaves pending for a withheld account of its own (one per transaction). From there
only a [confiscation](#fundsconfiscated--post-fundsconfiscate) moves it.

| | |
| --- | --- |
| Operation | `8 WithdrawalWithheld` |
| Reason | the caller's: `8 WithdrawalDeclineByPrm` or `91 WithdrawalRejectByRiskManager` |
| Idempotency key | `<transaction_id>:withdrawal_withheld` |
| Allowed flows | `player_pending_withdrawal → player_withheld` |

**Request:** `Payment` + `reason_id`.

**Rules:** `amount`: `player_pending_withdrawal → player_withheld(transaction)`.

**Example.** Alice requested €5 (an earlier step, not shown); PRM declines it.

<!-- example:withdrawal-withhold -->

`POST /withdrawal/withhold`

```json
[
  {"player_id": 101, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 500}, "provider": 1, "transaction_id": "00000000-0000-4000-8000-000000000007", "reason_id": 8}
]
```

**207** — receipt: `1 Posted`, journal entry **12**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **12** | 8 WithdrawalWithheld | 8 WithdrawalDeclineByPrm | `00000000-0000-4000-8000-000000000007:withdrawal_withheld` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 12 | 1 payment_transaction | 00000000-0000-4000-8000-000000000007 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 15 | #14 player_pending_withdrawal · p101 | #18 player_withheld · p101 · 00000000-0000-4000-8000-000000000007 | 500 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 29 | 15 | #14 player_pending_withdrawal · p101 | 8 | -500 | 0 |
| 30 | 15 | #18 player_withheld · p101 · 00000000-0000-4000-8000-000000000007 | 1 | +500 | 500 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #14 player_pending_withdrawal · p101 | EUR | 500 → 0 | 7 → 8 | Open |
| #18 player_withheld · p101 · 00000000-0000-4000-8000-000000000007 | EUR | new → 500 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 4
      },
      {
        "balance": 500,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "00000000-0000-4000-8000-000000000007",
        "status_id": 1,
        "type_id": 5
      }
    ],
    "journal_entry_id": 12,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## FundsConfiscated — `POST /funds/confiscate`

Money taken from a player for good (fraud, terms breach). A manual operation: the actor and the
comment are required and stored on the entry.

| | |
| --- | --- |
| Operation | `9 FundsConfiscated` |
| Reason | `104 FundsConfiscated`, fixed |
| Idempotency key | the caller's |
| Needs an actor | yes |
| Allowed flows | `player_available → house_confiscation` · `player_pending_withdrawal → house_confiscation` · `player_withheld → house_confiscation` |

**Request:** `PlayerOperation` + `funds`, `from` (`ConfiscatedFrom`: 1 Available, 2 PendingWithdrawal,
3 Withheld), `transaction_id` (optional uuid: for `Withheld`, the withdrawal whose withheld account
it is), `actor`, `comment`.

**Rules:** `amount`: the chosen account `→ house_confiscation`.

**Refused when** `from` is Withheld without a `transaction_id` (`Invalid`); the account doesn't hold
the amount (`InsufficientFunds`).

**Example.** Alice's withheld €5 is confiscated.

<!-- example:funds-confiscate -->

`POST /funds/confiscate`

```json
[
  {"player_id": 101, "idempotency_key": "confiscation-2026-12-14-101", "funds": {"money_type_id": 1, "currency_id": 978, "amount": 500}, "from": 3, "transaction_id": "00000000-0000-4000-8000-000000000007", "actor": "anna.ops", "comment": "Fraud case #4411: withheld withdrawal confiscated"}
]
```

**207** — receipt: `1 Posted`, journal entry **13**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key | actor | comment |
|---|---|---|---|---|---|
| **13** | 9 FundsConfiscated | 104 FundsConfiscated | `confiscation-2026-12-14-101` | anna.ops | Fraud case #4411: withheld withdrawal confiscated |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 16 | #18 player_withheld · p101 · 00000000-0000-4000-8000-000000000007 | #19 house_confiscation · shard 25 | 500 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 31 | 16 | #18 player_withheld · p101 · 00000000-0000-4000-8000-000000000007 | 2 | -500 | 0 |
| 32 | 16 | #19 house_confiscation · shard 25 | 1 | +500 | 500 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #18 player_withheld · p101 · 00000000-0000-4000-8000-000000000007 | EUR | 500 → 0 | 1 → 2 | Open |
| #19 house_confiscation · shard 25 | EUR | new → 500 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "00000000-0000-4000-8000-000000000007",
        "status_id": 1,
        "type_id": 5
      },
      {
        "balance": 500,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "25",
        "status_id": 1,
        "type_id": 42
      }
    ],
    "journal_entry_id": 13,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## DebtWrittenOff — `POST /debt/write_off`

The house forgives a player's **whole** debt in one money config. A manual operation: actor and
comment required.

| | |
| --- | --- |
| Operation | `11 DebtWrittenOff` |
| Reason | `106 DebtWrittenOff`, fixed |
| Idempotency key | the caller's |
| Needs an actor | yes |
| Allowed flows | `house_bad_debt_expense → player_debt` |

**Request:** `PlayerOperation` + `money_config`, `actor`, `comment`.

**Rules** — on the locked balances: what the player owes now:
`house_bad_debt_expense → player_debt` (the debt returns to 0).

**Refused when** there is no debt (`PreconditionFailed`, "no debt to write off").

**Example.** Grace owes €35 after a [casino rollback](casino.md#casinorolledback--post-casinoroll_back);
staff writes it off.

<!-- example:debt-write-off -->

`POST /debt/write_off`

```json
[
  {"player_id": 107, "idempotency_key": "write-off-107-1", "money_config": {"money_type_id": 1, "currency_id": 978}, "actor": "anna.ops", "comment": "Casino rollback debt, not collectable"}
]
```

**207** — receipt: `1 Posted`, journal entry **50**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key | actor | comment |
|---|---|---|---|---|---|
| **50** | 11 DebtWrittenOff | 106 DebtWrittenOff | `write-off-107-1` | anna.ops | Casino rollback debt, not collectable |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 73 | #57 house_bad_debt_expense · shard 63 | #52 player_debt · p107 | 3500 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 145 | 73 | #57 house_bad_debt_expense · shard 63 | 1 | -3500 | -3500 |
| 146 | 73 | #52 player_debt · p107 | 2 | +3500 | 0 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #52 player_debt · p107 | EUR | -3500 → 0 | 1 → 2 | Open |
| #57 house_bad_debt_expense · shard 63 | EUR | new → -3500 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 107,
        "ref": "",
        "status_id": 1,
        "type_id": 9
      },
      {
        "balance": -3500,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "63",
        "status_id": 1,
        "type_id": 56
      }
    ],
    "journal_entry_id": 50,
    "result": 1
  }
]
```

</details>

<!-- /example -->
