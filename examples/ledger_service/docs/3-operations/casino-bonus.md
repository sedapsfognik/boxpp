# Casino bonus (wallet v2)

[← Casino](casino.md) · [Operations](README.md)

A casino bonus gives the player bonus money to play with, under conditions the **casino** tracks
(wagering, expiry). The ledger keeps what is **real money** around it, and the bonus's state:

- the **qualifying deposit** (the principal) is locked while the bonus is live: playable in the
  casino, not withdrawable (`player_bonus_deposit`);
- **winnings** made while it is live are held (`player_bonus_winnings`): the player's money, playable,
  not withdrawable until the bonus settles;
- the **cash-out allowance** says how much the bonus may still turn into real money
  (`bonus_allowance`, a counter);
- **live flags**: `bonus_live` (this bonus) and `bonus_live_slot` (any bonus of the player in this
  currency), so that **only one bonus per player and currency is live**.

The bonus money itself stays in the casino. When a bonus completes, the bonus money that becomes
real is paid from the campaign's budget (`house_bonus_expense · campaign`); whatever is above the
allowance is forfeited to the house (`house_bonus_forfeit`).

- [The accounts of one bonus](#the-accounts-of-one-bonus) · [The bonus states](#the-bonus-states)
- [CasinoDepositReserved](#casinodepositreserved--post-casinodepositreserve) · [CasinoDepositReleased](#casinodepositreleased--post-casinodepositrelease) · [CasinoBonusActivated](#casinobonusactivated--post-casinobonusactivate)
- [Bets and wins on a bonus](#bets-and-wins-on-a-bonus) · [CasinoBonusWinHeld](#casinobonuswinheld--post-casinobonuswinhold) · [CasinoBonusSettled](#casinobonussettled--post-casinobonussettle)

## The accounts of one bonus

| Account | Money | Holds |
| --- | --- | --- |
| `player_bonus_deposit · <bonus>` | real money | the principal |
| `player_bonus_winnings · <bonus>` | real money | held winnings |
| `bonus_allowance · <bonus>` | `Allowance` | what the bonus may still pay out as real money |
| `bonus_live · <bonus>` | `BonusSlot` | 1 while this bonus is live |
| `bonus_live_slot` (per player) | `BonusSlot` | 1 while any bonus of the player is live in this currency |
| `bonus_control_source` (house) | `Allowance` / `BonusSlot` | the counterpart of the allowances and the flags |

Every operation on a bonus reads (and locks) all of them, so the bonus's state can't change under it.

## The bonus states

The state is not stored anywhere: it is **read from the accounts**, under the lock.

| State | When | Bets | Wins | Settle |
| --- | --- | --- | --- | --- |
| `NotActive` | `bonus_live` open and 0 (not activated) | refused | refused | refused |
| `Active` | `bonus_live` = 1 | principal, then available, then held winnings | held | ends the bonus |
| `Completed` | `bonus_live` closed, `bonus_allowance` open | refused | paid within the allowance, the rest forfeited | later settles pay within the allowance |
| `Cancelled` | `bonus_live` closed, `bonus_allowance` closed | refused | forfeited | nothing |

**Two modes**: in *fixed mode* the cap is known at activation (`cashout_cap`, e.g. 5 × the deposit)
and the allowance opens with it; in *freespin mode* there is no cap at activation, and it is frozen
at settlement (`cashout_cap` on the settle).

---

## CasinoDepositReserved — `POST /casino/deposit/reserve`

At deposit approval (or right before activation), the qualifying deposit leaves available for a
reservation keyed by the deposit's uuid, so it can't be spent or withdrawn until a bonus takes it or
it is released.

| | |
| --- | --- |
| Operation | `45 CasinoDepositReserved` |
| Reason | `97 CasinoDepositReserved`, fixed |
| Idempotency key | `casino-deposit:<deposit_id>:reserve` |
| Links | `PaymentTransaction` (the deposit) |
| Allowed flows | `player_available → player_bonus_deposit` |

**Request:** `player_id`, `deposit_id` (uuid: the deposit's transaction), `funds`.

**Rules:** `amount`: `player_available → player_bonus_deposit(deposit_id)`.

**Example.** Eve deposited €100 (an earlier step) and reserves it for a bonus.

<!-- example:casino-deposit-reserve -->

`POST /casino/deposit/reserve`

```json
[
  {"player_id": 105, "deposit_id": "00000000-0000-4000-8000-000000000011", "funds": {"money_type_id": 1, "currency_id": 978, "amount": 10000}}
]
```

**207** — receipt: `1 Posted`, journal entry **52**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **52** | 45 CasinoDepositReserved | 97 CasinoDepositReserved | `casino-deposit:00000000-0000-4000-8000-000000000011:reserve` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 52 | 1 payment_transaction | 00000000-0000-4000-8000-000000000011 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 75 | #58 player_available · p105 | #61 player_bonus_deposit · p105 · 00000000-0000-4000-8000-000000000011 | 10000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 149 | 75 | #58 player_available · p105 | 2 | -10000 | 0 |
| 150 | 75 | #61 player_bonus_deposit · p105 · 00000000-0000-4000-8000-000000000011 | 1 | +10000 | 10000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #58 player_available · p105 | EUR | 10000 → 0 | 1 → 2 | Open |
| #61 player_bonus_deposit · p105 · 00000000-0000-4000-8000-000000000011 | EUR | new → 10000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 10000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "00000000-0000-4000-8000-000000000011",
        "status_id": 1,
        "type_id": 8
      }
    ],
    "journal_entry_id": 52,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## CasinoDepositReleased — `POST /casino/deposit/release`

No bonus took the reservation: it goes back to available and closes.

| | |
| --- | --- |
| Operation | `46 CasinoDepositReleased` |
| Reason | `98 CasinoDepositReleased`, fixed |
| Idempotency key | `casino-deposit:<deposit_id>:release` |
| Links | `PaymentTransaction` |
| Allowed flows | `player_bonus_deposit → player_available` |

**Request:** `player_id`, `money_config`, `deposit_id`.

**Rules** — on the locked balances: the whole reservation `player_bonus_deposit(deposit_id) →
player_available`; it closes.

**Refused when** a bonus already took it, or it was released (`PreconditionFailed`).

**Example.** Eve reserved another €20 deposit (an earlier step); no bonus takes it.

<!-- example:casino-deposit-release -->

`POST /casino/deposit/release`

```json
[
  {"player_id": 105, "money_config": {"money_type_id": 1, "currency_id": 978}, "deposit_id": "00000000-0000-4000-8000-000000000013"}
]
```

**207** — receipt: `1 Posted`, journal entry **66**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **66** | 46 CasinoDepositReleased | 98 CasinoDepositReleased | `casino-deposit:00000000-0000-4000-8000-000000000013:release` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 66 | 1 payment_transaction | 00000000-0000-4000-8000-000000000013 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 101 | #79 player_bonus_deposit · p105 · 00000000-0000-4000-8000-000000000013 | #58 player_available · p105 | 2000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 201 | 101 | #79 player_bonus_deposit · p105 · 00000000-0000-4000-8000-000000000013 | 2 | -2000 | 0 |
| 202 | 101 | #58 player_available · p105 | 11 | +2000 | 25000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #58 player_available · p105 | EUR | 23000 → 25000 | 10 → 11 | Open |
| #79 player_bonus_deposit · p105 · 00000000-0000-4000-8000-000000000013 | EUR | 2000 → 0 | 1 → 2 | Open → **Closed** |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 25000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "00000000-0000-4000-8000-000000000013",
        "status_id": 2,
        "type_id": 8
      }
    ],
    "journal_entry_id": 66,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## CasinoBonusActivated — `POST /casino/bonus/activate`

The bonus goes live: the deposit's reservation becomes the bonus's principal, the live flags go to
1, and (fixed mode) the allowance opens at the cap.

| | |
| --- | --- |
| Operation | `47 CasinoBonusActivated` |
| Reason | `99 CasinoBonusActivated`, fixed |
| Idempotency key | `wallet:<bonus_id>:activate` |
| Links | `Bonus`; `PaymentTransaction` with a deposit |
| Allowed flows | `player_bonus_deposit → player_bonus_deposit` · `bonus_control_source → bonus_allowance` · `bonus_control_source → bonus_live_slot` · `bonus_control_source → bonus_live` |

**Request:** `CasinoBonus` + `money_config`, `deposit_id` (optional uuid), `cashout_cap` (optional
`Funds`: fixed mode; absent in freespin mode).

**Rules:**

1. `1`: `bonus_control_source → bonus_live_slot` and `1`: `bonus_control_source → bonus_live(bonus)`.
2. Fixed mode: `cashout_cap`: `bonus_control_source → bonus_allowance(bonus)` (in `Allowance`).
3. With a deposit, on the locked balances: the whole reservation
   `player_bonus_deposit(deposit_id) → player_bonus_deposit(bonus)`; the reservation closes.

**Refused when** another bonus of the player is live in this currency (`PreconditionFailed`, decided:
one at a time); the bonus already settled; the reservation was released or taken by another bonus;
the cap is in another money config (`Invalid`).

**Example — fixed mode.** Eve's bonus `bonus-e1` takes her €100 reservation, with a €500 cap.

<!-- example:casino-bonus-activate -->

`POST /casino/bonus/activate`

```json
[
  {"player_id": 105, "bonus_id": "bonus-e1", "deposit_id": "00000000-0000-4000-8000-000000000011", "money_config": {"money_type_id": 1, "currency_id": 978}, "cashout_cap": {"money_type_id": 1, "currency_id": 978, "amount": 50000}}
]
```

**207** — receipt: `1 Posted`, journal entry **53**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **53** | 47 CasinoBonusActivated | 99 CasinoBonusActivated | `wallet:bonus-e1:activate` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 53 | 1 payment_transaction | 00000000-0000-4000-8000-000000000011 |
| 53 | 8 bonus | bonus-e1 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 76 | #66 bonus_control_source · shard 37 | #67 bonus_live_slot · p105 | 1 |
| 77 | #66 bonus_control_source · shard 37 | #68 bonus_live · p105 · bonus-e1 | 1 |
| 78 | #65 bonus_control_source · shard 37 | #64 bonus_allowance · p105 · bonus-e1 | 50000 |
| 79 | #61 player_bonus_deposit · p105 · 00000000-0000-4000-8000-000000000011 | #62 player_bonus_deposit · p105 · bonus-e1 | 10000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 151 | 76 | #66 bonus_control_source · shard 37 | 1 | -1 | -1 |
| 152 | 76 | #67 bonus_live_slot · p105 | 1 | +1 | 1 |
| 153 | 77 | #66 bonus_control_source · shard 37 | 2 | -1 | -2 |
| 154 | 77 | #68 bonus_live · p105 · bonus-e1 | 1 | +1 | 1 |
| 155 | 78 | #65 bonus_control_source · shard 37 | 1 | -50000 | -50000 |
| 156 | 78 | #64 bonus_allowance · p105 · bonus-e1 | 1 | +50000 | 50000 |
| 157 | 79 | #61 player_bonus_deposit · p105 · 00000000-0000-4000-8000-000000000011 | 2 | -10000 | 0 |
| 158 | 79 | #62 player_bonus_deposit · p105 · bonus-e1 | 1 | +10000 | 10000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #61 player_bonus_deposit · p105 · 00000000-0000-4000-8000-000000000011 | EUR | 10000 → 0 | 1 → 2 | Open → **Closed** |
| #62 player_bonus_deposit · p105 · bonus-e1 | EUR | new → 10000 | 1 | Open |
| #63 player_bonus_winnings · p105 · bonus-e1 | EUR | new, 0 | 0 | Open |
| #64 bonus_allowance · p105 · bonus-e1 | allowance EUR | new → 50000 | 1 | Open |
| #65 bonus_control_source · shard 37 | allowance EUR | new → -50000 | 1 | Open |
| #66 bonus_control_source · shard 37 | slot EUR | new → -2 | 2 | Open |
| #67 bonus_live_slot · p105 | slot EUR | new → 1 | 1 | Open |
| #68 bonus_live · p105 · bonus-e1 | slot EUR | new → 1 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "00000000-0000-4000-8000-000000000011",
        "status_id": 2,
        "type_id": 8
      },
      {
        "balance": 10000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "bonus-e1",
        "status_id": 1,
        "type_id": 8
      },
      {
        "balance": 50000,
        "currency_id": 978,
        "money_type_id": 1001,
        "owner_id": 105,
        "ref": "bonus-e1",
        "status_id": 1,
        "type_id": 23
      },
      {
        "balance": -50000,
        "currency_id": 978,
        "money_type_id": 1001,
        "owner_id": 0,
        "ref": "37",
        "status_id": 1,
        "type_id": 24
      },
      {
        "balance": -2,
        "currency_id": 978,
        "money_type_id": 1002,
        "owner_id": 0,
        "ref": "37",
        "status_id": 1,
        "type_id": 24
      },
      {
        "balance": 1,
        "currency_id": 978,
        "money_type_id": 1002,
        "owner_id": 105,
        "ref": "",
        "status_id": 1,
        "type_id": 25
      },
      {
        "balance": 1,
        "currency_id": 978,
        "money_type_id": 1002,
        "owner_id": 105,
        "ref": "bonus-e1",
        "status_id": 1,
        "type_id": 26
      }
    ],
    "journal_entry_id": 53,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — freespin mode.** Later, `bonus-e2` goes live with neither a deposit nor a cap. Its
accounts are created (read), only the flags move.

<!-- example:casino-bonus-activate-freespins -->

`POST /casino/bonus/activate`

```json
[
  {"player_id": 105, "bonus_id": "bonus-e2", "money_config": {"money_type_id": 1, "currency_id": 978}}
]
```

**207** — receipt: `1 Posted`, journal entry **60**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **60** | 47 CasinoBonusActivated | 99 CasinoBonusActivated | `wallet:bonus-e2:activate` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 60 | 8 bonus | bonus-e2 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 92 | #66 bonus_control_source · shard 37 | #67 bonus_live_slot · p105 | 1 |
| 93 | #66 bonus_control_source · shard 37 | #76 bonus_live · p105 · bonus-e2 | 1 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 183 | 92 | #66 bonus_control_source · shard 37 | 5 | -1 | -1 |
| 184 | 92 | #67 bonus_live_slot · p105 | 3 | +1 | 1 |
| 185 | 93 | #66 bonus_control_source · shard 37 | 6 | -1 | -2 |
| 186 | 93 | #76 bonus_live · p105 · bonus-e2 | 1 | +1 | 1 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #66 bonus_control_source · shard 37 | slot EUR | 0 → -2 | 4 → 6 | Open |
| #67 bonus_live_slot · p105 | slot EUR | 0 → 1 | 2 → 3 | Open |
| #73 player_bonus_deposit · p105 · bonus-e2 | EUR | new, 0 | 0 | Open |
| #74 player_bonus_winnings · p105 · bonus-e2 | EUR | new, 0 | 0 | Open |
| #75 bonus_allowance · p105 · bonus-e2 | allowance EUR | new, 0 | 0 | Open |
| #76 bonus_live · p105 · bonus-e2 | slot EUR | new → 1 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": -2,
        "currency_id": 978,
        "money_type_id": 1002,
        "owner_id": 0,
        "ref": "37",
        "status_id": 1,
        "type_id": 24
      },
      {
        "balance": 1,
        "currency_id": 978,
        "money_type_id": 1002,
        "owner_id": 105,
        "ref": "",
        "status_id": 1,
        "type_id": 25
      },
      {
        "balance": 1,
        "currency_id": 978,
        "money_type_id": 1002,
        "owner_id": 105,
        "ref": "bonus-e2",
        "status_id": 1,
        "type_id": 26
      }
    ],
    "journal_entry_id": 60,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## Bets and wins on a bonus

[`CasinoBetPlaced`](casino.md#casinobetplaced--post-casinobetplace) and
[`CasinoWinPaid`](casino.md#casinowinpaid--post-casinowinpay) with a `bonus_id`, decided on the
bonus's state:

**A stake** (the bonus must be `Active`): from the principal first, then available, then held
winnings, each `→ casino_aggregator_clearing`. A full stake the three can't cover is
`InsufficientFunds`; a partial one takes what they hold.

**A win**, by the state:

| State | The win goes |
| --- | --- |
| `Active` | `casino_aggregator_clearing → player_bonus_winnings(bonus)` |
| `Completed` | within the allowance to available (`bonus_allowance → bonus_control_source` by as much), the rest `→ house_bonus_forfeit` |
| `Cancelled` | `→ house_bonus_forfeit` |
| `NotActive` | refused (`PreconditionFailed`) |

**Example — a stake.** Eve stakes €30 on `bonus-e1`: all from the principal.

<!-- example:casino-bonus-bet -->

`POST /casino/bet/place`

```json
[
  {"player_id": 105, "aggregator_id": "evo", "round_id": "round-5", "aggregator_tx_id": "evo-tx-9", "reason_id": 74, "stake": {"money_type_id": 1, "currency_id": 978, "amount": 3000}, "bonus_id": "bonus-e1"}
]
```

**207** — receipt: `1 Posted`, journal entry **55**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **55** | 41 CasinoBetPlaced | 74 CasinoBet | `casino:evo-tx-9` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 55 | 4 game_round | round-5 |
| 55 | 6 aggregator_tx | evo-tx-9 |
| 55 | 8 bonus | bonus-e1 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 81 | #62 player_bonus_deposit · p105 · bonus-e1 | #70 casino_aggregator_clearing · evo:59 | 3000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 161 | 81 | #62 player_bonus_deposit · p105 · bonus-e1 | 2 | -3000 | 7000 |
| 162 | 81 | #70 casino_aggregator_clearing · evo:59 | 1 | +3000 | 3000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #62 player_bonus_deposit · p105 · bonus-e1 | EUR | 10000 → 7000 | 1 → 2 | Open |
| #70 casino_aggregator_clearing · evo:59 | EUR | new → 3000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 7000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "bonus-e1",
        "status_id": 1,
        "type_id": 8
      },
      {
        "balance": 3000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "evo:59",
        "status_id": 1,
        "type_id": 71
      }
    ],
    "journal_entry_id": 55,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — a win while live.** Eve wins €80: held.

<!-- example:casino-bonus-win -->

`POST /casino/win/pay`

```json
[
  {"player_id": 105, "aggregator_id": "evo", "round_id": "round-5", "aggregator_tx_id": "evo-tx-10", "reason_id": 75, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 8000}, "bonus_id": "bonus-e1"}
]
```

**207** — receipt: `1 Posted`, journal entry **56**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **56** | 42 CasinoWinPaid | 75 CasinoWin | `casino:evo-tx-10` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 56 | 4 game_round | round-5 |
| 56 | 6 aggregator_tx | evo-tx-10 |
| 56 | 8 bonus | bonus-e1 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 82 | #70 casino_aggregator_clearing · evo:59 | #63 player_bonus_winnings · p105 · bonus-e1 | 8000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 163 | 82 | #70 casino_aggregator_clearing · evo:59 | 2 | -8000 | -5000 |
| 164 | 82 | #63 player_bonus_winnings · p105 · bonus-e1 | 1 | +8000 | 8000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #63 player_bonus_winnings · p105 · bonus-e1 | EUR | 0 → 8000 | 0 → 1 | Open |
| #70 casino_aggregator_clearing · evo:59 | EUR | 3000 → -5000 | 1 → 2 | Open |
| #71 house_bonus_forfeit · shard 37 | EUR | new, 0 | 0 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 8000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "bonus-e1",
        "status_id": 1,
        "type_id": 10
      },
      {
        "balance": -5000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "evo:59",
        "status_id": 1,
        "type_id": 71
      }
    ],
    "journal_entry_id": 56,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — a win after a cancel.** `bonus-e2` was cancelled; a late win of €7 on its round is
forfeited.

<!-- example:casino-bonus-win-after-cancel -->

`POST /casino/win/pay`

```json
[
  {"player_id": 105, "aggregator_id": "evo", "round_id": "round-6", "aggregator_tx_id": "evo-tx-12", "reason_id": 75, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 700}, "bonus_id": "bonus-e2"}
]
```

**207** — receipt: `1 Posted`, journal entry **63**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **63** | 42 CasinoWinPaid | 75 CasinoWin | `casino:evo-tx-12` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 63 | 4 game_round | round-6 |
| 63 | 6 aggregator_tx | evo-tx-12 |
| 63 | 8 bonus | bonus-e2 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 98 | #77 casino_aggregator_clearing · evo:46 | #71 house_bonus_forfeit · shard 37 | 700 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 195 | 98 | #77 casino_aggregator_clearing · evo:46 | 2 | -700 | -2200 |
| 196 | 98 | #71 house_bonus_forfeit · shard 37 | 2 | +700 | 2200 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #71 house_bonus_forfeit · shard 37 | EUR | 1500 → 2200 | 1 → 2 | Open |
| #77 casino_aggregator_clearing · evo:46 | EUR | -1500 → -2200 | 1 → 2 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 2200,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "37",
        "status_id": 1,
        "type_id": 43
      },
      {
        "balance": -2200,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "evo:46",
        "status_id": 1,
        "type_id": 71
      }
    ],
    "journal_entry_id": 63,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## CasinoBonusWinHeld — `POST /casino/bonus/win/hold`

A poker result or a tournament prize while the player's casino bonus is live: that much of available
becomes held winnings, like a casino win would.

| | |
| --- | --- |
| Operation | `48 CasinoBonusWinHeld` |
| Reason | the caller's: the win's own (`16 WinLoss`, `24 ShowdownWinLoss`, `28 AwardTournamentPrizes`, …) |
| Idempotency key | the caller's |
| Links | `Bonus` |
| Allowed flows | `player_available → player_bonus_winnings` |

**Request:** `PlayerOperationWithReason` + `bonus_id`, `funds`.

**Rules:** `amount`: `player_available → player_bonus_winnings(bonus)`; the bonus must be `Active`.

**Refused when** the bonus isn't active (`PreconditionFailed`); available can't pay (`InsufficientFunds`).

**Example.** Eve wins €10 at poker while `bonus-e1` is live.

<!-- example:casino-bonus-win-hold -->

`POST /casino/bonus/win/hold`

```json
[
  {"player_id": 105, "idempotency_key": "hold:hand:table-3:77:105", "reason_id": 16, "bonus_id": "bonus-e1", "funds": {"money_type_id": 1, "currency_id": 978, "amount": 1000}}
]
```

**207** — receipt: `1 Posted`, journal entry **57**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **57** | 48 CasinoBonusWinHeld | 16 WinLoss | `hold:hand:table-3:77:105` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 57 | 8 bonus | bonus-e1 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 83 | #58 player_available · p105 | #63 player_bonus_winnings · p105 · bonus-e1 | 1000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 165 | 83 | #58 player_available · p105 | 4 | -1000 | 1000 |
| 166 | 83 | #63 player_bonus_winnings · p105 · bonus-e1 | 2 | +1000 | 9000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #58 player_available · p105 | EUR | 2000 → 1000 | 3 → 4 | Open |
| #63 player_bonus_winnings · p105 · bonus-e1 | EUR | 8000 → 9000 | 1 → 2 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 1000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 9000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "bonus-e1",
        "status_id": 1,
        "type_id": 10
      }
    ],
    "journal_entry_id": 57,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## CasinoBonusSettled — `POST /casino/bonus/settle`

The casino settles a bonus: **completed** (wagering met) or **cancelled** (forfeited, expired).
Later settles of a completed bonus (late wins, refunds), each with its own `settlement_id`, pay
within what is left of the allowance.

| | |
| --- | --- |
| Operation | `49 CasinoBonusSettled` |
| Reason | `93 CasinoBonusCompleted` when completed, `96 CasinoBonusForfeiture` when cancelled |
| Idempotency key | `wallet:<bonus_id>:settle:<settlement_id>` |
| Links | `Bonus`, `Campaign` |
| Allowed flows | `player_bonus_winnings → player_available` · `player_bonus_winnings → house_bonus_forfeit` · `house_bonus_expense → player_available` · `player_bonus_deposit → player_available` · `bonus_control_source ↔ bonus_allowance` · `bonus_live_slot → bonus_control_source` · `bonus_live → bonus_control_source` |

**Request:** `CasinoBonus` + `campaign_id` (whose budget pays the bonus money), `settlement_id` (the
bonus's id for the main settle), `bonus_balance` (`FundsOrZero`: the casino's bonus money being
settled), `completed` (bool), `cashout_cap` (optional: freespin mode, the cap frozen now).

**Rules — a live bonus completes**, on the locked balances:

1. The principal: `player_bonus_deposit(bonus) → player_available`.
2. The flags back: `bonus_live → bonus_control_source` 1, `bonus_live_slot → bonus_control_source` 1.
3. Freespin mode: the frozen cap `bonus_control_source → bonus_allowance`.
4. `released = min(held winnings + bonus_balance, allowance)`, held winnings first:
   `player_bonus_winnings → player_available` (up to `released`), the rest of the winnings
   `→ house_bonus_forfeit`; the remaining `released` is bonus money
   `house_bonus_expense(campaign) → player_available`.
5. The allowance shrinks by `released`: `bonus_allowance → bonus_control_source`.
6. The deposit, winnings and live accounts close; the allowance stays open (that is "Completed").

**Rules — a live bonus is cancelled:** the principal back to available; the flags back; all held
winnings `→ house_bonus_forfeit`; the allowance emptied; the deposit, winnings, live and allowance
accounts close.

**Rules — later settles:** `Completed` + completed: `min(bonus_balance, allowance)` from the
campaign to available, the allowance shrinks; `Cancelled`, or `Completed` + cancelled: nothing
(`NothingToPost`).

**Refused when** the bonus was never activated (`PreconditionFailed`); a cap in another money
config (`Invalid`).

**Example — completed.** `bonus-e1`: principal €70 left, €90 held (€80 casino + €10 poker), €40 of
bonus money, allowance €500. Released: min(90 + 40, 500) = €130 — the €90 held, then €40 from the
campaign. The allowance drops to €370; Eve's available gets €70 + €90 + €40.

<!-- example:casino-bonus-settle -->

`POST /casino/bonus/settle`

```json
[
  {"player_id": 105, "bonus_id": "bonus-e1", "campaign_id": "welcome-v2", "settlement_id": "bonus-e1", "bonus_balance": {"money_type_id": 1, "currency_id": 978, "amount": 4000}, "completed": true}
]
```

**207** — receipt: `1 Posted`, journal entry **58**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **58** | 49 CasinoBonusSettled | 93 CasinoBonusCompleted | `wallet:bonus-e1:settle:bonus-e1` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 58 | 8 bonus | bonus-e1 |
| 58 | 10 campaign | welcome-v2 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 84 | #62 player_bonus_deposit · p105 · bonus-e1 | #58 player_available · p105 | 7000 |
| 85 | #68 bonus_live · p105 · bonus-e1 | #66 bonus_control_source · shard 37 | 1 |
| 86 | #67 bonus_live_slot · p105 | #66 bonus_control_source · shard 37 | 1 |
| 87 | #63 player_bonus_winnings · p105 · bonus-e1 | #58 player_available · p105 | 9000 |
| 88 | #72 house_bonus_expense · welcome-v2 | #58 player_available · p105 | 4000 |
| 89 | #64 bonus_allowance · p105 · bonus-e1 | #65 bonus_control_source · shard 37 | 13000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 167 | 84 | #62 player_bonus_deposit · p105 · bonus-e1 | 3 | -7000 | 0 |
| 168 | 84 | #58 player_available · p105 | 5 | +7000 | 8000 |
| 169 | 85 | #68 bonus_live · p105 · bonus-e1 | 2 | -1 | 0 |
| 170 | 85 | #66 bonus_control_source · shard 37 | 3 | +1 | -1 |
| 171 | 86 | #67 bonus_live_slot · p105 | 2 | -1 | 0 |
| 172 | 86 | #66 bonus_control_source · shard 37 | 4 | +1 | 0 |
| 173 | 87 | #63 player_bonus_winnings · p105 · bonus-e1 | 3 | -9000 | 0 |
| 174 | 87 | #58 player_available · p105 | 6 | +9000 | 17000 |
| 175 | 88 | #72 house_bonus_expense · welcome-v2 | 1 | -4000 | -4000 |
| 176 | 88 | #58 player_available · p105 | 7 | +4000 | 21000 |
| 177 | 89 | #64 bonus_allowance · p105 · bonus-e1 | 2 | -13000 | 37000 |
| 178 | 89 | #65 bonus_control_source · shard 37 | 2 | +13000 | -37000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #58 player_available · p105 | EUR | 1000 → 21000 | 4 → 7 | Open |
| #62 player_bonus_deposit · p105 · bonus-e1 | EUR | 7000 → 0 | 2 → 3 | Open → **Closed** |
| #63 player_bonus_winnings · p105 · bonus-e1 | EUR | 9000 → 0 | 2 → 3 | Open → **Closed** |
| #64 bonus_allowance · p105 · bonus-e1 | allowance EUR | 50000 → 37000 | 1 → 2 | Open |
| #65 bonus_control_source · shard 37 | allowance EUR | -50000 → -37000 | 1 → 2 | Open |
| #66 bonus_control_source · shard 37 | slot EUR | -2 → 0 | 2 → 4 | Open |
| #67 bonus_live_slot · p105 | slot EUR | 1 → 0 | 1 → 2 | Open |
| #68 bonus_live · p105 · bonus-e1 | slot EUR | 1 → 0 | 1 → 2 | Open → **Closed** |
| #72 house_bonus_expense · welcome-v2 | EUR | new → -4000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 21000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "bonus-e1",
        "status_id": 2,
        "type_id": 8
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "bonus-e1",
        "status_id": 2,
        "type_id": 10
      },
      {
        "balance": -4000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "welcome-v2",
        "status_id": 1,
        "type_id": 50
      },
      {
        "balance": 37000,
        "currency_id": 978,
        "money_type_id": 1001,
        "owner_id": 105,
        "ref": "bonus-e1",
        "status_id": 1,
        "type_id": 23
      },
      {
        "balance": -37000,
        "currency_id": 978,
        "money_type_id": 1001,
        "owner_id": 0,
        "ref": "37",
        "status_id": 1,
        "type_id": 24
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1002,
        "owner_id": 0,
        "ref": "37",
        "status_id": 1,
        "type_id": 24
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1002,
        "owner_id": 105,
        "ref": "",
        "status_id": 1,
        "type_id": 25
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1002,
        "owner_id": 105,
        "ref": "bonus-e1",
        "status_id": 2,
        "type_id": 26
      }
    ],
    "journal_entry_id": 58,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — a late settle.** A late win settles €20 more of bonus money, within the €370 left.

<!-- example:casino-bonus-settle-late -->

`POST /casino/bonus/settle`

```json
[
  {"player_id": 105, "bonus_id": "bonus-e1", "campaign_id": "welcome-v2", "settlement_id": "late-win-1", "bonus_balance": {"money_type_id": 1, "currency_id": 978, "amount": 2000}, "completed": true}
]
```

**207** — receipt: `1 Posted`, journal entry **59**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **59** | 49 CasinoBonusSettled | 93 CasinoBonusCompleted | `wallet:bonus-e1:settle:late-win-1` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 59 | 8 bonus | bonus-e1 |
| 59 | 10 campaign | welcome-v2 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 90 | #72 house_bonus_expense · welcome-v2 | #58 player_available · p105 | 2000 |
| 91 | #64 bonus_allowance · p105 · bonus-e1 | #65 bonus_control_source · shard 37 | 2000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 179 | 90 | #72 house_bonus_expense · welcome-v2 | 2 | -2000 | -6000 |
| 180 | 90 | #58 player_available · p105 | 8 | +2000 | 23000 |
| 181 | 91 | #64 bonus_allowance · p105 · bonus-e1 | 3 | -2000 | 35000 |
| 182 | 91 | #65 bonus_control_source · shard 37 | 3 | +2000 | -35000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #58 player_available · p105 | EUR | 21000 → 23000 | 7 → 8 | Open |
| #64 bonus_allowance · p105 · bonus-e1 | allowance EUR | 37000 → 35000 | 2 → 3 | Open |
| #65 bonus_control_source · shard 37 | allowance EUR | -37000 → -35000 | 2 → 3 | Open |
| #72 house_bonus_expense · welcome-v2 | EUR | -4000 → -6000 | 1 → 2 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 23000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -6000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "welcome-v2",
        "status_id": 1,
        "type_id": 50
      },
      {
        "balance": 35000,
        "currency_id": 978,
        "money_type_id": 1001,
        "owner_id": 105,
        "ref": "bonus-e1",
        "status_id": 1,
        "type_id": 23
      },
      {
        "balance": -35000,
        "currency_id": 978,
        "money_type_id": 1001,
        "owner_id": 0,
        "ref": "37",
        "status_id": 1,
        "type_id": 24
      }
    ],
    "journal_entry_id": 59,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — cancelled.** `bonus-e2` (freespin mode) won €15, held; the casino cancels it: the €15 is
forfeited, every account of the bonus closes.

<!-- example:casino-bonus-cancel -->

`POST /casino/bonus/settle`

```json
[
  {"player_id": 105, "bonus_id": "bonus-e2", "campaign_id": "welcome-v2", "settlement_id": "bonus-e2", "bonus_balance": {"money_type_id": 1, "currency_id": 978, "amount": 0}, "completed": false}
]
```

**207** — receipt: `1 Posted`, journal entry **62**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **62** | 49 CasinoBonusSettled | 96 CasinoBonusForfeiture | `wallet:bonus-e2:settle:bonus-e2` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 62 | 8 bonus | bonus-e2 |
| 62 | 10 campaign | welcome-v2 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 95 | #76 bonus_live · p105 · bonus-e2 | #66 bonus_control_source · shard 37 | 1 |
| 96 | #67 bonus_live_slot · p105 | #66 bonus_control_source · shard 37 | 1 |
| 97 | #74 player_bonus_winnings · p105 · bonus-e2 | #71 house_bonus_forfeit · shard 37 | 1500 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 189 | 95 | #76 bonus_live · p105 · bonus-e2 | 2 | -1 | 0 |
| 190 | 95 | #66 bonus_control_source · shard 37 | 7 | +1 | -1 |
| 191 | 96 | #67 bonus_live_slot · p105 | 4 | -1 | 0 |
| 192 | 96 | #66 bonus_control_source · shard 37 | 8 | +1 | 0 |
| 193 | 97 | #74 player_bonus_winnings · p105 · bonus-e2 | 2 | -1500 | 0 |
| 194 | 97 | #71 house_bonus_forfeit · shard 37 | 1 | +1500 | 1500 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #66 bonus_control_source · shard 37 | slot EUR | -2 → 0 | 6 → 8 | Open |
| #67 bonus_live_slot · p105 | slot EUR | 1 → 0 | 3 → 4 | Open |
| #71 house_bonus_forfeit · shard 37 | EUR | 0 → 1500 | 0 → 1 | Open |
| #73 player_bonus_deposit · p105 · bonus-e2 | EUR | 0 | 0 | Open → **Closed** |
| #74 player_bonus_winnings · p105 · bonus-e2 | EUR | 1500 → 0 | 1 → 2 | Open → **Closed** |
| #75 bonus_allowance · p105 · bonus-e2 | allowance EUR | 0 | 0 | Open → **Closed** |
| #76 bonus_live · p105 · bonus-e2 | slot EUR | 1 → 0 | 1 → 2 | Open → **Closed** |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 105,
        "ref": "bonus-e2",
        "status_id": 2,
        "type_id": 10
      },
      {
        "balance": 1500,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "37",
        "status_id": 1,
        "type_id": 43
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1002,
        "owner_id": 0,
        "ref": "37",
        "status_id": 1,
        "type_id": 24
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1002,
        "owner_id": 105,
        "ref": "",
        "status_id": 1,
        "type_id": 25
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1002,
        "owner_id": 105,
        "ref": "bonus-e2",
        "status_id": 2,
        "type_id": 26
      }
    ],
    "journal_entry_id": 62,
    "result": 1
  }
]
```

</details>

<!-- /example -->
