# Tournaments

[← Operations](README.md)

A tournament keeps **real money and chips apart**:

- the **prize pool** (`tournament_pool · T`, owner `Pool`) holds the buy-ins: the participants'
  money, owed back to them as prizes — not the house's income;
- the **fee** (the platform's tournament rake) goes to the house at once (`house_fee_income`);
- the **chips** are their own money type (`TournamentChips`, currency `TournamentChip`), issued by
  the tournament's **chip issuer** (`tournament_chip_issuer · T`, negative: minus the chips in play)
  onto the player's tournament table (`player_in_play · session`), moved between players by hands,
  and burned back to the issuer when the player leaves.

```
 available ── buy-in ──▶ tournament_pool ── prizes ──▶ available
     │                        ▲   └── rest at close ──▶ house_fee_income
     └──── fee ──────────────────────────────────────▶ house_fee_income
                              └── overlay ◀── house_overlay_expense

 tournament_chip_issuer ── chips ──▶ player_in_play(session) ◀── hands ──▶ … ── cash out / refund ──▶ issuer
```

**Chips move only with money** (decided): a rebuy or add-on is another `TournamentBoughtIn`; leaving
the table is `TournamentCashedOut`. There is no operation that issues chips alone. At the end, every
chip has been burned and the pool is empty: both accounts close at 0.

- [TournamentBoughtIn](#tournamentboughtin--post-tournamentbuy_in) · [TournamentRefunded](#tournamentrefunded--post-tournamentrefund) · [Hands with chips](#hands-with-chips) · [TournamentCashedOut](#tournamentcashedout--post-tournamentcash_out) · [TournamentPrizeAwarded](#tournamentprizeawarded--post-tournamentprizeaward) · [TournamentClosed](#tournamentclosed--post-tournamentclose)

Every tournament entry links the tournament (`Competition`).

---

## TournamentBoughtIn — `POST /tournament/buy_in`

A registration, rebuy or add-on: the buy-in to the pool, the fee to the house, the chips issued. Paid
from available, or from a waitlist entry, which closes.

| | |
| --- | --- |
| Operation | `34 TournamentBoughtIn` |
| Reason | the caller's: `12 BuyIn`, `13 Rebuy` or `14 AutoRebuy` |
| Idempotency key | the caller's |
| Allowed flows | `player_available → tournament_pool` · `player_available → house_fee_income` · `player_in_waitlist → tournament_pool` · `player_in_waitlist → house_fee_income` · `player_in_waitlist → player_available` · `tournament_chip_issuer → player_in_play` |

**Request:** `TournamentSeat` + `buy_in` (`FundsOrZero`, 0 for a freeroll), `fee` (`FundsOrZero`),
`chips` (`FundsOrZero`, in chips; 0 if issued later), `reason_id`, `waitlist_entry_id` (optional).

**Rules — from available:**

1. `chips`: `tournament_chip_issuer(T) → player_in_play(session)`.
2. `buy_in`: `player_available → tournament_pool(T)`.
3. `fee`: `player_available → house_fee_income`.
4. Only what moves is written (a freeroll has no buy-in transfer).

**Rules — from a waitlist entry**, on the locked balances: the entry pays the buy-in, then the fee;
available covers what the entry lacks; what the entry holds beyond both goes back to available; the
entry closes. The chips are issued as above.

**Refused when** the buy-in and fee are in different money configs (`Invalid`); all three amounts
are 0 (`Invalid`: nothing to post); the waitlist entry is closed (`PreconditionFailed`).

**Example — from available.** Alice registers for T-100: €10 buy-in, €1 fee, 10,000 chips.

<!-- example:tournament-buy-in -->

`POST /tournament/buy_in`

```json
[
  {"player_id": 101, "idempotency_key": "T-100:101:register", "tournament_id": "T-100", "session_id": "T-100-table-1", "buy_in": {"money_type_id": 1, "currency_id": 978, "amount": 1000}, "fee": {"money_type_id": 1, "currency_id": 978, "amount": 100}, "chips": {"money_type_id": 4, "currency_id": 2001, "amount": 10000}, "reason_id": 12}
]
```

**207** — receipt: `1 Posted`, journal entry **29**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **29** | 34 TournamentBoughtIn | 12 BuyIn | `T-100:101:register` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 29 | 5 competition | T-100 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 41 | #35 tournament_chip_issuer · T-100 | #34 player_in_play · p101 · T-100-table-1 | 10000 |
| 42 | #1 player_available · p101 | #33 tournament_pool · T-100 | 1000 |
| 43 | #1 player_available · p101 | #15 house_fee_income · shard 25 | 100 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 81 | 41 | #35 tournament_chip_issuer · T-100 | 1 | -10000 | -10000 |
| 82 | 41 | #34 player_in_play · p101 · T-100-table-1 | 1 | +10000 | 10000 |
| 83 | 42 | #1 player_available · p101 | 10 | -1000 | 1530 |
| 84 | 42 | #33 tournament_pool · T-100 | 1 | +1000 | 1000 |
| 85 | 43 | #1 player_available · p101 | 11 | -100 | 1430 |
| 86 | 43 | #15 house_fee_income · shard 25 | 2 | +100 | 250 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 2530 → 1430 | 9 → 11 | Open |
| #15 house_fee_income · shard 25 | EUR | 150 → 250 | 1 → 2 | Open |
| #33 tournament_pool · T-100 | EUR | new → 1000 | 1 | Open |
| #34 player_in_play · p101 · T-100-table-1 | chips | new → 10000 | 1 | Open |
| #35 tournament_chip_issuer · T-100 | chips | new → -10000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 1430,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 1000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "T-100",
        "status_id": 1,
        "type_id": 30
      },
      {
        "balance": 250,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "25",
        "status_id": 1,
        "type_id": 41
      },
      {
        "balance": 10000,
        "currency_id": 2001,
        "money_type_id": 4,
        "owner_id": 101,
        "ref": "T-100-table-1",
        "status_id": 1,
        "type_id": 3
      },
      {
        "balance": -10000,
        "currency_id": 2001,
        "money_type_id": 4,
        "owner_id": 0,
        "ref": "T-100",
        "status_id": 1,
        "type_id": 31
      }
    ],
    "journal_entry_id": 29,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — from a waitlist entry.** Bob waited with €12 in `wl-T-100-102`: €10 to the pool, €1 fee,
€1 back, the entry closed.

<!-- example:tournament-buy-in-waitlist -->

`POST /tournament/buy_in`

```json
[
  {"player_id": 102, "idempotency_key": "T-100:102:register", "tournament_id": "T-100", "session_id": "T-100-table-1", "waitlist_entry_id": "wl-T-100-102", "buy_in": {"money_type_id": 1, "currency_id": 978, "amount": 1000}, "fee": {"money_type_id": 1, "currency_id": 978, "amount": 100}, "chips": {"money_type_id": 4, "currency_id": 2001, "amount": 10000}, "reason_id": 12}
]
```

**207** — receipt: `1 Posted`, journal entry **31**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **31** | 34 TournamentBoughtIn | 12 BuyIn | `T-100:102:register` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 31 | 5 competition | T-100 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 45 | #35 tournament_chip_issuer · T-100 | #38 player_in_play · p102 · T-100-table-1 | 10000 |
| 46 | #36 player_in_waitlist · p102 · wl-T-100-102 | #33 tournament_pool · T-100 | 1000 |
| 47 | #36 player_in_waitlist · p102 · wl-T-100-102 | #37 house_fee_income · shard 0 | 100 |
| 48 | #36 player_in_waitlist · p102 · wl-T-100-102 | #6 player_available · p102 | 100 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 89 | 45 | #35 tournament_chip_issuer · T-100 | 2 | -10000 | -20000 |
| 90 | 45 | #38 player_in_play · p102 · T-100-table-1 | 1 | +10000 | 10000 |
| 91 | 46 | #36 player_in_waitlist · p102 · wl-T-100-102 | 2 | -1000 | 200 |
| 92 | 46 | #33 tournament_pool · T-100 | 2 | +1000 | 2000 |
| 93 | 47 | #36 player_in_waitlist · p102 · wl-T-100-102 | 3 | -100 | 100 |
| 94 | 47 | #37 house_fee_income · shard 0 | 1 | +100 | 100 |
| 95 | 48 | #36 player_in_waitlist · p102 · wl-T-100-102 | 4 | -100 | 0 |
| 96 | 48 | #6 player_available · p102 | 10 | +100 | 4800 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #6 player_available · p102 | EUR | 4700 → 4800 | 9 → 10 | Open |
| #33 tournament_pool · T-100 | EUR | 1000 → 2000 | 1 → 2 | Open |
| #35 tournament_chip_issuer · T-100 | chips | -10000 → -20000 | 1 → 2 | Open |
| #36 player_in_waitlist · p102 · wl-T-100-102 | EUR | 1200 → 0 | 1 → 4 | Open → **Closed** |
| #37 house_fee_income · shard 0 | EUR | new → 100 | 1 | Open |
| #38 player_in_play · p102 · T-100-table-1 | chips | new → 10000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 4800,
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
        "ref": "wl-T-100-102",
        "status_id": 2,
        "type_id": 2
      },
      {
        "balance": 2000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "T-100",
        "status_id": 1,
        "type_id": 30
      },
      {
        "balance": 100,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "0",
        "status_id": 1,
        "type_id": 41
      },
      {
        "balance": 10000,
        "currency_id": 2001,
        "money_type_id": 4,
        "owner_id": 102,
        "ref": "T-100-table-1",
        "status_id": 1,
        "type_id": 3
      },
      {
        "balance": -20000,
        "currency_id": 2001,
        "money_type_id": 4,
        "owner_id": 0,
        "ref": "T-100",
        "status_id": 1,
        "type_id": 31
      }
    ],
    "journal_entry_id": 31,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## TournamentRefunded — `POST /tournament/refund`

A tournament cancelled for a player (a logic error, maintenance): the buy-in comes back from the
pool, the fee from the house, and the player's chips are burned.

| | |
| --- | --- |
| Operation | `31 TournamentRefunded` |
| Reason | the caller's: `22 TournamentLogicErrorRestore` or `23 TournamentMaintenanceRestore` |
| Idempotency key | the caller's |
| Allowed flows | `tournament_pool → player_available` · `house_fee_income → player_available` · `player_in_play → tournament_chip_issuer` |

**Request:** `TournamentSeat` + `buy_in`, `fee` (`FundsOrZero`, same money config), `reason_id`,
`chip_config` (the chips' money config).

**Rules:**

1. `buy_in`: `tournament_pool(T) → player_available`.
2. `fee`: `house_fee_income → player_available`.
3. On the locked balances: every chip the player holds at the session
   `player_in_play(session) → tournament_chip_issuer(T)`; the chip account closes.

**Example.** Carol registered for T-100 (an earlier step) and is refunded.

<!-- example:tournament-refund -->

`POST /tournament/refund`

```json
[
  {"player_id": 103, "idempotency_key": "T-100:103:refund", "tournament_id": "T-100", "session_id": "T-100-table-1", "buy_in": {"money_type_id": 1, "currency_id": 978, "amount": 1000}, "fee": {"money_type_id": 1, "currency_id": 978, "amount": 100}, "reason_id": 22, "chip_config": {"money_type_id": 4, "currency_id": 2001}}
]
```

**207** — receipt: `1 Posted`, journal entry **33**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **33** | 31 TournamentRefunded | 22 TournamentLogicErrorRestore | `T-100:103:refund` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 33 | 5 competition | T-100 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 52 | #33 tournament_pool · T-100 | #10 player_available · p103 | 1000 |
| 53 | #39 house_fee_income · shard 51 | #10 player_available · p103 | 100 |
| 54 | #40 player_in_play · p103 · T-100-table-1 | #35 tournament_chip_issuer · T-100 | 10000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 103 | 52 | #33 tournament_pool · T-100 | 4 | -1000 | 2000 |
| 104 | 52 | #10 player_available · p103 | 7 | +1000 | 16900 |
| 105 | 53 | #39 house_fee_income · shard 51 | 2 | -100 | 0 |
| 106 | 53 | #10 player_available · p103 | 8 | +100 | 17000 |
| 107 | 54 | #40 player_in_play · p103 · T-100-table-1 | 2 | -10000 | 0 |
| 108 | 54 | #35 tournament_chip_issuer · T-100 | 4 | +10000 | -20000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #10 player_available · p103 | EUR | 15900 → 17000 | 6 → 8 | Open |
| #33 tournament_pool · T-100 | EUR | 3000 → 2000 | 3 → 4 | Open |
| #35 tournament_chip_issuer · T-100 | chips | -30000 → -20000 | 3 → 4 | Open |
| #39 house_fee_income · shard 51 | EUR | 100 → 0 | 1 → 2 | Open |
| #40 player_in_play · p103 · T-100-table-1 | chips | 10000 → 0 | 1 → 2 | Open → **Closed** |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 17000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 103,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 2000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "T-100",
        "status_id": 1,
        "type_id": 30
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "51",
        "status_id": 1,
        "type_id": 41
      },
      {
        "balance": 0,
        "currency_id": 2001,
        "money_type_id": 4,
        "owner_id": 103,
        "ref": "T-100-table-1",
        "status_id": 2,
        "type_id": 3
      },
      {
        "balance": -20000,
        "currency_id": 2001,
        "money_type_id": 4,
        "owner_id": 0,
        "ref": "T-100",
        "status_id": 1,
        "type_id": 31
      }
    ],
    "journal_entry_id": 33,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## Hands with chips

Chips change hands through the same [hand settlement](poker.md#pokerhandnetssettled--post-pokerhand_netssettle)
as cash tables, in the chips' money config, on the tournament table (`table_id` = the session). A
tournament hand usually has no rake (rake 0: no rake points). A player who busts (`left_table`, 0
chips left) has the chip account closed by the hand.

**Example.** Alice wins all of Bob's 10,000 chips; Bob is out.

<!-- example:tournament-hand -->

`POST /poker/hand_nets/settle`

```json
[
  {"idempotency_key": "hand:T-100-table-1:1", "table_id": "T-100-table-1", "hand_id": "T-100-1", "rake": {"money_type_id": 4, "currency_id": 2001, "amount": 0}, "reason_id": 16, "players": [{"player_id": 101, "net": {"money_type_id": 4, "currency_id": 2001, "amount": 10000}, "participation": 0, "left_table": false}, {"player_id": 102, "net": {"money_type_id": 4, "currency_id": 2001, "amount": -10000}, "participation": 0, "left_table": true}]}
]
```

**207** — receipt: `1 Posted`, journal entry **34**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **34** | 27 PokerHandNetsSettled | 16 WinLoss | `hand:T-100-table-1:1` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 34 | 3 game_session | T-100-table-1 |
| 34 | 4 game_round | T-100-1 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 55 | #38 player_in_play · p102 · T-100-table-1 | #34 player_in_play · p101 · T-100-table-1 | 10000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 109 | 55 | #38 player_in_play · p102 · T-100-table-1 | 2 | -10000 | 0 |
| 110 | 55 | #34 player_in_play · p101 · T-100-table-1 | 2 | +10000 | 20000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #34 player_in_play · p101 · T-100-table-1 | chips | 10000 → 20000 | 1 → 2 | Open |
| #38 player_in_play · p102 · T-100-table-1 | chips | 10000 → 0 | 1 → 2 | Open → **Closed** |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 20000,
        "currency_id": 2001,
        "money_type_id": 4,
        "owner_id": 101,
        "ref": "T-100-table-1",
        "status_id": 1,
        "type_id": 3
      },
      {
        "balance": 0,
        "currency_id": 2001,
        "money_type_id": 4,
        "owner_id": 102,
        "ref": "T-100-table-1",
        "status_id": 2,
        "type_id": 3
      }
    ],
    "journal_entry_id": 34,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## TournamentCashedOut — `POST /tournament/cash_out`

The player leaves the tournament table: **every chip** they hold there is burned back to the issuer,
and the chip account closes. (Prizes are paid separately, in money.)

| | |
| --- | --- |
| Operation | `37 TournamentCashedOut` |
| Reason | `20 TournamentCashout`, fixed |
| Idempotency key | the caller's |
| Allowed flows | `player_in_play → tournament_chip_issuer` |

**Request:** `TournamentSeat` + `money_config` (the chips').

**Rules** — on the locked balances: all chips `player_in_play(session) → tournament_chip_issuer(T)`;
the account closes. With no chips, nothing moves (`NothingToPost`).

**Example.** Alice, the last player, leaves with 20,000 chips.

<!-- example:tournament-cash-out -->

`POST /tournament/cash_out`

```json
[
  {"player_id": 101, "idempotency_key": "T-100:101:cash-out", "tournament_id": "T-100", "session_id": "T-100-table-1", "money_config": {"money_type_id": 4, "currency_id": 2001}}
]
```

**207** — receipt: `1 Posted`, journal entry **35**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **35** | 37 TournamentCashedOut | 20 TournamentCashout | `T-100:101:cash-out` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 35 | 5 competition | T-100 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 56 | #34 player_in_play · p101 · T-100-table-1 | #35 tournament_chip_issuer · T-100 | 20000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 111 | 56 | #34 player_in_play · p101 · T-100-table-1 | 3 | -20000 | 0 |
| 112 | 56 | #35 tournament_chip_issuer · T-100 | 5 | +20000 | 0 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #34 player_in_play · p101 · T-100-table-1 | chips | 20000 → 0 | 2 → 3 | Open → **Closed** |
| #35 tournament_chip_issuer · T-100 | chips | -20000 → 0 | 4 → 5 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 0,
        "currency_id": 2001,
        "money_type_id": 4,
        "owner_id": 101,
        "ref": "T-100-table-1",
        "status_id": 2,
        "type_id": 3
      },
      {
        "balance": 0,
        "currency_id": 2001,
        "money_type_id": 4,
        "owner_id": 0,
        "ref": "T-100",
        "status_id": 1,
        "type_id": 31
      }
    ],
    "journal_entry_id": 35,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## TournamentPrizeAwarded — `POST /tournament/prize/award`

A prize from the pool to one player's available. When the pool can't cover it (a guaranteed prize
larger than the buy-ins), the **house tops the pool up first** (the overlay), so the pool never goes
below zero.

| | |
| --- | --- |
| Operation | `33 TournamentPrizeAwarded` |
| Reason | `28 AwardTournamentPrizes`, fixed |
| Idempotency key | `tournament:<tournament_id>:prize:<prize_id>` |
| Allowed flows | `tournament_pool → player_available` · `house_overlay_expense → tournament_pool` |

**Request:** `player_id`, `tournament_id`, `prize_id` (`ExternalRefId`: which prize — a place, a
knockout; a player may win several), `funds`.

**Rules** — on the locked balances:

1. `lacking = amount − pool`; when positive: `house_overlay_expense → tournament_pool(T)`.
2. `amount`: `tournament_pool(T) → player_available`.

**Example — from the pool.** Alice wins €15 of T-100's €20 pool. (The overlay account is read and so
created, with 0.)

<!-- example:tournament-prize -->

`POST /tournament/prize/award`

```json
[
  {"player_id": 101, "tournament_id": "T-100", "prize_id": "place-1", "funds": {"money_type_id": 1, "currency_id": 978, "amount": 1500}}
]
```

**207** — receipt: `1 Posted`, journal entry **36**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **36** | 33 TournamentPrizeAwarded | 28 AwardTournamentPrizes | `tournament:T-100:prize:place-1` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 36 | 5 competition | T-100 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 57 | #33 tournament_pool · T-100 | #1 player_available · p101 | 1500 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 113 | 57 | #33 tournament_pool · T-100 | 5 | -1500 | 500 |
| 114 | 57 | #1 player_available · p101 | 12 | +1500 | 2930 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 1430 → 2930 | 11 → 12 | Open |
| #33 tournament_pool · T-100 | EUR | 2000 → 500 | 4 → 5 | Open |
| #41 house_overlay_expense · shard 51 | EUR | new, 0 | 0 | Open |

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
        "balance": 500,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "T-100",
        "status_id": 1,
        "type_id": 30
      }
    ],
    "journal_entry_id": 36,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — with an overlay.** Carol is alone in T-200 (€5 in the pool) and its guaranteed prize is
€8: the house adds €3.

<!-- example:tournament-prize-overlay -->

`POST /tournament/prize/award`

```json
[
  {"player_id": 103, "tournament_id": "T-200", "prize_id": "place-1", "funds": {"money_type_id": 1, "currency_id": 978, "amount": 800}}
]
```

**207** — receipt: `1 Posted`, journal entry **39**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **39** | 33 TournamentPrizeAwarded | 28 AwardTournamentPrizes | `tournament:T-200:prize:place-1` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 39 | 5 competition | T-200 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 60 | #43 house_overlay_expense · shard 62 | #42 tournament_pool · T-200 | 300 |
| 61 | #42 tournament_pool · T-200 | #10 player_available · p103 | 800 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 119 | 60 | #43 house_overlay_expense · shard 62 | 1 | -300 | -300 |
| 120 | 60 | #42 tournament_pool · T-200 | 2 | +300 | 800 |
| 121 | 61 | #42 tournament_pool · T-200 | 3 | -800 | 0 |
| 122 | 61 | #10 player_available · p103 | 10 | +800 | 17300 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #10 player_available · p103 | EUR | 16500 → 17300 | 9 → 10 | Open |
| #42 tournament_pool · T-200 | EUR | 500 → 0 | 1 → 3 | Open |
| #43 house_overlay_expense · shard 62 | EUR | new → -300 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 17300,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 103,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "T-200",
        "status_id": 1,
        "type_id": 30
      },
      {
        "balance": -300,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "62",
        "status_id": 1,
        "type_id": 54
      }
    ],
    "journal_entry_id": 39,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## TournamentClosed — `POST /tournament/close`

The tournament is over: what is left in the pool goes to the house, and the pool and the chip
issuer close.

| | |
| --- | --- |
| Operation | `36 TournamentClosed` |
| Reason | `100 TournamentClosed`, fixed |
| Idempotency key | `tournament:<tournament_id>:close` |
| Allowed flows | `tournament_pool → house_fee_income` |

**Request:** `tournament_id`, `money_config` (the pool's), `chip_config` (the chips').

**Rules** — on the locked balances:

1. The pool's rest: `tournament_pool(T) → house_fee_income`.
2. The pool and the chip issuer close; both must end at 0.
3. A pool already closed: nothing to do.

**Refused when** chips are still in play (the issuer isn't 0: `PreconditionFailed`, "account to
close would keep a balance").

**Example — with a rest.** T-100's pool keeps €5 after the prize; the house takes it.

<!-- example:tournament-close -->

`POST /tournament/close`

```json
[
  {"tournament_id": "T-100", "money_config": {"money_type_id": 1, "currency_id": 978}, "chip_config": {"money_type_id": 4, "currency_id": 2001}}
]
```

**207** — receipt: `1 Posted`, journal entry **37**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **37** | 36 TournamentClosed | 100 TournamentClosed | `tournament:T-100:close` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 37 | 5 competition | T-100 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 58 | #33 tournament_pool · T-100 | #39 house_fee_income · shard 51 | 500 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 115 | 58 | #33 tournament_pool · T-100 | 6 | -500 | 0 |
| 116 | 58 | #39 house_fee_income · shard 51 | 3 | +500 | 500 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #33 tournament_pool · T-100 | EUR | 500 → 0 | 5 → 6 | Open → **Closed** |
| #35 tournament_chip_issuer · T-100 | chips | 0 | 5 | Open → **Closed** |
| #39 house_fee_income · shard 51 | EUR | 0 → 500 | 2 → 3 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "T-100",
        "status_id": 2,
        "type_id": 30
      },
      {
        "balance": 500,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "51",
        "status_id": 1,
        "type_id": 41
      }
    ],
    "journal_entry_id": 37,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — an empty pool.** T-200's pool is empty and it issued no chips: nothing moves
(`NothingToPost`, no entry), but the pool and the issuer still close. The issuer account is created
just to be closed.

<!-- example:tournament-close-empty -->

`POST /tournament/close`

```json
[
  {"tournament_id": "T-200", "money_config": {"money_type_id": 1, "currency_id": 978}, "chip_config": {"money_type_id": 4, "currency_id": 2001}}
]
```

**207** — receipt: `3 NothingToPost`

**Rows written**

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #42 tournament_pool · T-200 | EUR | 0 | 3 | Open → **Closed** |
| #44 house_fee_income · shard 62 | EUR | new, 0 | 0 | Open |
| #45 tournament_chip_issuer · T-200 | chips | new, 0 | 0 | Closed |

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
