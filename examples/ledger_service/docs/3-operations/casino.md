# Casino

[← Operations](README.md) · [Casino bonus →](casino-bonus.md)

Casino games run at an **aggregator** (a game provider); the ledger books its callbacks. Stakes go
to the aggregator's clearing account, wins come from it. The aggregator has 64 of them, one per
shard: a round uses `casino_aggregator_clearing · <aggregator_id>:<shard>`, the shard chosen from its
`round_id`, so a round's bet, win and rollback meet on one account and a busy aggregator's
callbacks don't queue on one row ([shards](../2-catalogue.md#account-ref-types)). The sum of the 64 is
the players' net result there: positive, the players lost more than they won.

Every callback is identified by the aggregator's transaction id: the idempotency key is
`casino:<aggregator_tx_id>`, so a callback delivered twice is one entry. Every casino entry links its
round (`GameRound`) and its callback (`AggregatorTx`), and the bonus (`Bonus`) when the round
belongs to one. A round with a `bonus_id` follows the [casino bonus](casino-bonus.md) rules; this
page is the round without one.

- [CasinoBetPlaced](#casinobetplaced--post-casinobetplace) · [CasinoWinPaid](#casinowinpaid--post-casinowinpay) · [CasinoRolledBack](#casinorolledback--post-casinoroll_back)

All three take a `CasinoRound` ([request shapes](README.md#request-shapes)): `player_id`,
`aggregator_id`, `round_id`, `aggregator_tx_id`, `bonus_id` (optional), `reason_id`. An
`aggregator_id` is at most 61 characters: its clearing account's ref adds `:` and the shard.

---

## CasinoBetPlaced — `POST /casino/bet/place`

A stake: the player pays the aggregator.

| | |
| --- | --- |
| Operation | `41 CasinoBetPlaced` |
| Reason | the caller's: `74 CasinoBet`, or `94 CasinoWageringBet` for a stake that counts toward a bonus's wagering |
| Idempotency key | `casino:<aggregator_tx_id>` |
| Allowed flows | `player_available → casino_aggregator_clearing` · `player_bonus_deposit → casino_aggregator_clearing` · `player_bonus_winnings → casino_aggregator_clearing` |

**Request:** `CasinoRound` + `stake` (`Funds`), `partial` (optional bool).

**Rules:**

- `stake`: `player_available → casino_aggregator_clearing(aggregator, the round's shard)`.
- **Partial** (`partial: true`, the casino's wagering bets): on the locked balances, take what
  available holds, up to the stake; the receipt shows what was taken.
- With a `bonus_id`: [a bet on a bonus](casino-bonus.md#bets-and-wins-on-a-bonus).

**Refused when** available can't pay a full stake (`InsufficientFunds`); a partial stake finds
nothing (`PreconditionFailed`, "no money for the stake").

**Example.** Alice stakes €5.

<!-- example:casino-bet -->

`POST /casino/bet/place`

```json
[
  {"player_id": 101, "aggregator_id": "evo", "round_id": "round-1", "aggregator_tx_id": "evo-tx-1", "reason_id": 74, "stake": {"money_type_id": 1, "currency_id": 978, "amount": 500}}
]
```

**207** — receipt: `1 Posted`, journal entry **40**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **40** | 41 CasinoBetPlaced | 74 CasinoBet | `casino:evo-tx-1` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 40 | 4 game_round | round-1 |
| 40 | 6 aggregator_tx | evo-tx-1 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 62 | #1 player_available · p101 | #46 casino_aggregator_clearing · evo:7 | 500 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 123 | 62 | #1 player_available · p101 | 13 | -500 | 2430 |
| 124 | 62 | #46 casino_aggregator_clearing · evo:7 | 1 | +500 | 500 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 2930 → 2430 | 12 → 13 | Open |
| #46 casino_aggregator_clearing · evo:7 | EUR | new → 500 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 2430,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 500,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "evo:7",
        "status_id": 1,
        "type_id": 71
      }
    ],
    "journal_entry_id": 40,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — partial.** Frank has €3 (a sign-up bonus) and places a €5 wagering bet with `partial`:
the ledger takes his €3.

<!-- example:casino-bet-partial -->

`POST /casino/bet/place`

```json
[
  {"player_id": 106, "aggregator_id": "evo", "round_id": "round-3", "aggregator_tx_id": "evo-tx-5", "reason_id": 94, "stake": {"money_type_id": 1, "currency_id": 978, "amount": 500}, "partial": true}
]
```

**207** — receipt: `1 Posted`, journal entry **44**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **44** | 41 CasinoBetPlaced | 94 CasinoWageringBet | `casino:evo-tx-5` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 44 | 4 game_round | round-3 |
| 44 | 6 aggregator_tx | evo-tx-5 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 66 | #48 player_available · p106 | #50 casino_aggregator_clearing · evo:45 | 300 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 131 | 66 | #48 player_available · p106 | 2 | -300 | 0 |
| 132 | 66 | #50 casino_aggregator_clearing · evo:45 | 1 | +300 | 300 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #48 player_available · p106 | EUR | 300 → 0 | 1 → 2 | Open |
| #50 casino_aggregator_clearing · evo:45 | EUR | new → 300 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 106,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 300,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "evo:45",
        "status_id": 1,
        "type_id": 71
      }
    ],
    "journal_entry_id": 44,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## CasinoWinPaid — `POST /casino/win/pay`

A win, or a refund that names no bet: the aggregator pays the player. A win of **0 is a lost
round**: accepted, nothing moves.

| | |
| --- | --- |
| Operation | `42 CasinoWinPaid` |
| Reason | the caller's: `75 CasinoWin` or `76 CasinoRefund` |
| Idempotency key | `casino:<aggregator_tx_id>` |
| Allowed flows | `casino_aggregator_clearing → player_available` · `casino_aggregator_clearing → house_bonus_forfeit` · `casino_aggregator_clearing → player_bonus_winnings` · `bonus_allowance → bonus_control_source` |

**Request:** `CasinoRound` + `funds` (`FundsOrZero`).

**Rules:** `amount`: `casino_aggregator_clearing(aggregator, the round's shard) → player_available`; 0 → `NothingToPost`, no entry.
With a `bonus_id`: [a win on a bonus](casino-bonus.md#bets-and-wins-on-a-bonus).

**Example.** Alice wins €12 on round 1.

<!-- example:casino-win -->

`POST /casino/win/pay`

```json
[
  {"player_id": 101, "aggregator_id": "evo", "round_id": "round-1", "aggregator_tx_id": "evo-tx-2", "reason_id": 75, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 1200}}
]
```

**207** — receipt: `1 Posted`, journal entry **41**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **41** | 42 CasinoWinPaid | 75 CasinoWin | `casino:evo-tx-2` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 41 | 4 game_round | round-1 |
| 41 | 6 aggregator_tx | evo-tx-2 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 63 | #46 casino_aggregator_clearing · evo:7 | #1 player_available · p101 | 1200 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 125 | 63 | #46 casino_aggregator_clearing · evo:7 | 2 | -1200 | -700 |
| 126 | 63 | #1 player_available · p101 | 14 | +1200 | 3630 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 2430 → 3630 | 13 → 14 | Open |
| #46 casino_aggregator_clearing · evo:7 | EUR | 500 → -700 | 1 → 2 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 3630,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -700,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "evo:7",
        "status_id": 1,
        "type_id": 71
      }
    ],
    "journal_entry_id": 41,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — a lost round.** Alice staked €2 on round 2 and lost: the win callback carries 0.
Nothing is written; because no entry exists, a repeat of the same callback is `NothingToPost` again.

<!-- example:casino-win-zero -->

`POST /casino/win/pay`

```json
[
  {"player_id": 101, "aggregator_id": "evo", "round_id": "round-2", "aggregator_tx_id": "evo-tx-4", "reason_id": 75, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 0}}
]
```

**207** — receipt: `3 NothingToPost`

**Rows written**

_No rows written._

<details><summary>The full response</summary>

```json
[
  {
    "balances": [],
    "result": 3
  }
]
```

</details>

<!-- /example -->

---

## CasinoRolledBack — `POST /casino/roll_back`

The aggregator cancels earlier callbacks of a round (`target_tx_ids`): their stakes come back to the
player and their wins go back to the aggregator, **in one entry**. When the player no longer has the
money a win gave, what is missing becomes the player's **debt** — the available balance is never
negative. A refund of one bet (`CasinoRefund` naming its bet) is the same operation.

| | |
| --- | --- |
| Operation | `44 CasinoRolledBack` |
| Reason | the caller's: `77 CasinoRollback`, or `76 CasinoRefund` of one bet |
| Idempotency key | `casino:<aggregator_tx_id>` (the rollback's own callback) |
| Links | the round, the rollback's callback and every target's callback (`AggregatorTx`), and every target's journal entry (`JournalEntry`) |
| Allowed flows | `casino_aggregator_clearing → player_available` · `player_available → casino_aggregator_clearing` · `player_debt → casino_aggregator_clearing` · the bonus flows (`player_bonus_deposit`, `player_bonus_winnings`, `house_bonus_forfeit`, `bonus_allowance`) |

**Request:** `CasinoRound` + `money_config`, `target_tx_ids` (the callback ids rolled back).

**Rules:**

1. Each target is found by its callback id; every target must have been posted.
2. The entry **acts on** the targets' entries: checked under the locks, a target that was reversed
   or already rolled back refuses the rollback, and a rolled-back entry can never be reversed. The
   money can't come back twice.
3. From the targets' transfers with the aggregator, on the locked balances, booked on the clearing
   account of the rollback's round (its shard, whichever account the targets used):
   `net = stakes back − wins back` for the player's available.
   - `net > 0`: `casino_aggregator_clearing → player_available`.
   - `net < 0`: what available holds of it `player_available → casino_aggregator_clearing`; the rest
     `player_debt → casino_aggregator_clearing`.
4. Targets on a bonus (stakes from its deposit or held winnings, wins held): they go back to where
   they came from while the bonus is live; after it settled, its deposit comes back to available
   and held-winnings stakes are paid within the allowance (the rest forfeited); a forfeited win is
   taken back from `house_bonus_forfeit`. **A win already settled with a completed bonus is refused
   for manual review** (`PreconditionFailed`, decided D-R6).

**Refused when** a target was never posted (`PreconditionFailed`, "rollback target not posted: …"); a
target was reversed or rolled back already (`PreconditionFailed`); the targets belong to a bonus the
request doesn't name (`PreconditionFailed`).

**Example — the win was spent.** Grace deposited €10, staked it (`evo-tx-6`), won €50 (`evo-tx-7`) and
asked to withdraw €45, leaving €5. The aggregator rolls the round back: the stake comes back (+€10),
the win goes back (−€50): net −€40. Her €5 pays part; €35 becomes debt (later
[written off](payments.md#debtwrittenoff--post-debtwrite_off)).

<!-- example:casino-roll-back -->

`POST /casino/roll_back`

```json
[
  {"player_id": 107, "aggregator_id": "evo", "round_id": "round-4", "aggregator_tx_id": "evo-tx-8", "reason_id": 77, "money_config": {"money_type_id": 1, "currency_id": 978}, "target_tx_ids": ["evo-tx-6", "evo-tx-7"]}
]
```

**207** — receipt: `1 Posted`, journal entry **49**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **49** | 44 CasinoRolledBack | 77 CasinoRollback | `casino:evo-tx-8` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 49 | 4 game_round | round-4 |
| 49 | 6 aggregator_tx | evo-tx-6 |
| 49 | 6 aggregator_tx | evo-tx-7 |
| 49 | 6 aggregator_tx | evo-tx-8 |
| 49 | 11 journal_entry | 46 |
| 49 | 11 journal_entry | 47 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 71 | #51 player_available · p107 | #54 casino_aggregator_clearing · evo:8 | 500 |
| 72 | #52 player_debt · p107 | #54 casino_aggregator_clearing · evo:8 | 3500 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 141 | 71 | #51 player_available · p107 | 5 | -500 | 0 |
| 142 | 71 | #54 casino_aggregator_clearing · evo:8 | 3 | +500 | -3500 |
| 143 | 72 | #52 player_debt · p107 | 1 | -3500 | -3500 |
| 144 | 72 | #54 casino_aggregator_clearing · evo:8 | 4 | +3500 | 0 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #51 player_available · p107 | EUR | 500 → 0 | 4 → 5 | Open |
| #52 player_debt · p107 | EUR | 0 → -3500 | 0 → 1 | Open |
| #54 casino_aggregator_clearing · evo:8 | EUR | -4000 → 0 | 2 → 4 | Open |
| #56 house_bonus_forfeit · shard 63 | EUR | new, 0 | 0 | Open |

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
        "type_id": 1
      },
      {
        "balance": -3500,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 107,
        "ref": "",
        "status_id": 1,
        "type_id": 9
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "evo:8",
        "status_id": 1,
        "type_id": 71
      }
    ],
    "journal_entry_id": 49,
    "result": 1
  }
]
```

</details>

<!-- /example -->
