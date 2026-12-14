# Corrections and refusals

[← Operations](README.md)

- [EntryReversed](#entryreversed--post-entryreverse): correcting an entry
- Refusals: [InsufficientFunds](#insufficientfunds) · [AccountClosed](#accountclosed) · [IdempotencyConflict](#idempotencyconflict) · [Invalid](#invalid) · [PreconditionFailed](#preconditionfailed) · [Unavailable](#unavailable) · [a bad request (400)](#a-bad-request-400)
- [Batches](#batches): several operations in one call

---

## EntryReversed — `POST /entry/reverse`

The correction of a wrong entry: a **new** entry that moves every transfer of the original back —
the same amounts, from each transfer's "to" account to its "from" account — under the original's
operation. The original is never touched.

| | |
| --- | --- |
| Operation | the original's (and its version) |
| Reason | the caller's: why the correction (e.g. `3 LogicErrorRestore`) |
| Idempotency key | `reverse:<journal_entry_id>` |
| Links | the original's |
| Stored | `reverses_journal_entry_id` = the original; actor and comment |

**Request:** `journal_entry_id`, `actor`, `comment`, `reason_id`.

**Rules:**

1. Every transfer of the original, mirrored. The allowed flows are the original operation's, read
   backwards.
2. **At most once** per entry: a second reversal answers `AlreadyPosted` with the first reversal.
3. **A reversal is never reversed** (`Invalid`): post the right operation instead.
4. An entry a casino rollback acted on can't be reversed (`PreconditionFailed`).
5. The money must be there and the accounts open: reversing a deposit the player already spent is
   `InsufficientFunds`; an account closed since is `AccountClosed`.

**Example.** Alice's €3 compensation was meant for someone else.

<!-- example:entry-reverse -->

`POST /entry/reverse`

```json
[
  {"journal_entry_id": 67, "actor": "anna.ops", "comment": "Compensation paid to the wrong player", "reason_id": 3}
]
```

**207** — receipt: `1 Posted`, journal entry **76**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key | reverses | actor | comment |
|---|---|---|---|---|---|---|
| **76** | 51 CompensationPaid | 3 LogicErrorRestore | `reverse:67` | 67 | anna.ops | Compensation paid to the wrong player |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 112 | #1 player_available · p101 | #80 house_compensation_expense · shard 25 | 300 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 223 | 112 | #1 player_available · p101 | 20 | -300 | 2930 |
| 224 | 112 | #80 house_compensation_expense · shard 25 | 2 | +300 | 0 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 3230 → 2930 | 19 → 20 | Open |
| #80 house_compensation_expense · shard 25 | EUR | -300 → 0 | 1 → 2 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 2930,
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
        "owner_id": 0,
        "ref": "25",
        "status_id": 1,
        "type_id": 53
      }
    ],
    "journal_entry_id": 76,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — the same reversal again.**

<!-- example:entry-reverse-again -->

`POST /entry/reverse`

```json
[
  {"journal_entry_id": 67, "actor": "anna.ops", "comment": "Compensation paid to the wrong player", "reason_id": 3}
]
```

**207** — receipt: `2 AlreadyPosted`, journal entry **76**

**Rows written**

_No rows written._

<details><summary>The full response</summary>

```json
[
  {
    "balances": [],
    "journal_entry_id": 76,
    "result": 2
  }
]
```

</details>

<!-- /example -->

**Example — reversing the reversal.**

<!-- example:entry-reverse-reversal -->

`POST /entry/reverse`

```json
[
  {"journal_entry_id": 76, "actor": "anna.ops", "comment": "Undo the undo", "reason_id": 3}
]
```

**207** — receipt: `8 Invalid` — “a reversal can't be reversed”

**Rows written**

_No rows written._

<details><summary>The full response</summary>

```json
[
  {
    "balances": [],
    "error": "a reversal can't be reversed",
    "result": 8
  }
]
```

</details>

<!-- /example -->

---

## The refusals

A refused operation writes **nothing** — no entry, no posting, not even the accounts it would have
created — and its receipt says why. Retrying a refusal other than `Unavailable` gives the same
answer until something changes.

### InsufficientFunds

An account that may not go negative would. Checked at every posting inside the entry, not only at
the end. Frank (€0 left) tries to send €1:

<!-- example:refusal-insufficient -->

`POST /p2p/transfer`

```json
[
  {"from_player_id": 106, "to_player_id": 101, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 100}, "idempotency_key": "p2p-frank-alice-1"}
]
```

**207** — receipt: `4 InsufficientFunds` — “insufficient funds on player_available ({"currency_id":978,"money_type_id":1,"owner_id":106,"ref":"","type_id":1})”

**Rows written**

_No rows written._

<details><summary>The full response</summary>

```json
[
  {
    "balances": [],
    "error": "insufficient funds on player_available ({\"currency_id\":978,\"money_type_id\":1,\"owner_id\":106,\"ref\":\"\",\"type_id\":1})",
    "result": 4
  }
]
```

</details>

<!-- /example -->

### AccountClosed

An account the entry would move is closed. Alice left table 7, and a rakeback is sent to her chips
there:

<!-- example:refusal-closed -->

`POST /poker/rakeback/pay`

```json
[
  {"player_id": 101, "idempotency_key": "rakeback-2026-12-14-101-table", "funds": {"money_type_id": 1, "currency_id": 978, "amount": 30}, "table_id": "table-7"}
]
```

**207** — receipt: `5 AccountClosed` — “ledger account closed: {"currency_id":978,"money_type_id":1,"owner_id":101,"ref":"table-7","type_id":3}”

**Rows written**

_No rows written._

<details><summary>The full response</summary>

```json
[
  {
    "balances": [],
    "error": "ledger account closed: {\"currency_id\":978,\"money_type_id\":1,\"owner_id\":101,\"ref\":\"table-7\",\"type_id\":3}",
    "result": 5
  }
]
```

</details>

<!-- /example -->

### IdempotencyConflict

The key was used before for a different request (the receipt names that entry). Alice's first
deposit key, sent again with €200 instead of €100:

<!-- example:refusal-conflict -->

`POST /deposit/approve`

```json
[
  {"player_id": 101, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 20000}, "provider": 1, "transaction_id": "00000000-0000-4000-8000-000000000001"}
]
```

**207** — receipt: `7 IdempotencyConflict`, journal entry **1** — “idempotency key 00000000-0000-4000-8000-000000000001:deposit_approved was used for a different request”

**Rows written**

_No rows written._

<details><summary>The full response</summary>

```json
[
  {
    "balances": [],
    "error": "idempotency key 00000000-0000-4000-8000-000000000001:deposit_approved was used for a different request",
    "journal_entry_id": 1,
    "result": 7
  }
]
```

</details>

<!-- /example -->

### Invalid

The request breaks the chart or the rule: a disallowed flow, an account of the wrong shape, amounts
in mismatched money configs, a reversal of a reversal, a transfer from an account to itself.

<!-- example:refusal-invalid -->

`POST /p2p/transfer`

```json
[
  {"from_player_id": 101, "to_player_id": 101, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 100}, "idempotency_key": "p2p-alice-alice-1"}
]
```

**207** — receipt: `8 Invalid` — “transfer from and to are the same ledger account”

**Rows written**

_No rows written._

<details><summary>The full response</summary>

```json
[
  {
    "balances": [],
    "error": "transfer from and to are the same ledger account",
    "result": 8
  }
]
```

</details>

<!-- /example -->

### PreconditionFailed

The rule refused on the locked balances: nothing held to release, the waitlist entry already
closed, the bonus not live, another bonus live, a rollback target missing or already rolled back, an
account to close that would keep a balance. See each operation's "Refused when".

### Unavailable

The database failed (not retried), or killed the transaction — a deadlock, a serialization failure,
a lock timeout — in each of 10 attempts. Nothing was posted; retrying the same item
is safe (idempotency makes a retry of something that did commit `AlreadyPosted`). Over RabbitMQ the
message is requeued.

### A bad request (400)

A body that isn't a list of valid requests — a missing field, an amount of 0 where at least 1 is
required, an unknown enum number — is answered **400 for the whole call**, before any item runs, with
the error and its item's index. Nothing is posted.

Two transfers, the second for €0: neither is posted, the first included.

<!-- example:refusal-bad-request -->

`POST /p2p/transfer`

```json
[
  {"from_player_id": 102, "to_player_id": 103, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 500}, "idempotency_key": "p2p-bob-carol-2"},
  {"from_player_id": 102, "to_player_id": 103, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 0}, "idempotency_key": "p2p-bob-carol-3"}
]
```

**400**

```json
{
  "error": "Body validation error: [1] [amount] Field 'amount' value 0 is less than minimum allowed value 1"
}
```

**Rows written**

_No rows written._

<!-- /example -->

---

## Batches

Every posting endpoint takes a **list** of operations and answers **207 Multi-Status** with a list of
receipts in the same order, one per item. Items are **independent**: each is its own entry, its own
transaction and its own idempotency key; one refused item doesn't stop the others, and a batch sent
again returns the same entries item by item. (There is no all-or-nothing batch.)

**Example.** Carol and Frank each send Bob €5; Frank has nothing left.

<!-- example:batch -->

`POST /p2p/transfer`

```json
[
  {"from_player_id": 103, "to_player_id": 102, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 500}, "idempotency_key": "p2p-carol-bob-1"},
  {"from_player_id": 106, "to_player_id": 102, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 500}, "idempotency_key": "p2p-frank-bob-1"}
]
```

**207** — receipts:

1. `1 Posted`, journal entry **77**
2. `4 InsufficientFunds` — “insufficient funds on player_available ({"currency_id":978,"money_type_id":1,"owner_id":106,"ref":"","type_id":1})”

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **77** | 53 P2pTransferred | 48 TransferMoneyP2P | `p2p-carol-bob-1` |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 113 | #10 player_available · p103 | #6 player_available · p102 | 500 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 225 | 113 | #10 player_available · p103 | 11 | -500 | 16800 |
| 226 | 113 | #6 player_available · p102 | 13 | +500 | 6100 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #6 player_available · p102 | EUR | 5600 → 6100 | 12 → 13 | Open |
| #10 player_available · p103 | EUR | 17300 → 16800 | 10 → 11 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 6100,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 16800,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 103,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      }
    ],
    "journal_entry_id": 77,
    "result": 1
  },
  {
    "balances": [],
    "error": "insufficient funds on player_available ({\"currency_id\":978,\"money_type_id\":1,\"owner_id\":106,\"ref\":\"\",\"type_id\":1})",
    "result": 4
  }
]
```

</details>

<!-- /example -->
