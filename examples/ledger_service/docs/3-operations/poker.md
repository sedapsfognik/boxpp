# Poker

[← Operations](README.md)

Cash tables. A player's chips on a table are an account of their own, `player_in_play · table`,
holding the stack **as of the last finished hand**: chips in the middle of a hand are the game
server's business; the ledger books each finished hand as one entry. A waitlist entry is an account
too, `player_in_waitlist · entry`, holding the buy-in set aside while the player waits.

```
 available ── reserve ──▶ waitlist entry ── seat ──▶ table ◀── hands ──▶ other players' tables
     ▲   ◀──── return ────────┘                        │              └─ rake ──▶ house_rake
     └──────────────── cash out / restore ─────────────┘           rake points ──▶ player_rake_points
```

The limits (minimum buy-in, low balance, the rejoin rule, game transfers) are the caller's: the
ledger books what the caller allowed, and refuses only what would break the money.

- [PokerWaitlistReserved](#pokerwaitlistreserved--post-pokerwaitlistreserve) · [PokerWaitlistReturned](#pokerwaitlistreturned--post-pokerwaitlistreturn) · [PokerBoughtIn](#pokerboughtin--post-pokerbuy_in)
- [PokerHandNetsSettled](#pokerhandnetssettled--post-pokerhand_netssettle) · [Rake points](#rake-points) · [PokerHandSettled](#pokerhandsettled--no-endpoint-yet)
- [PokerRakebackPaid](#pokerrakebackpaid--post-pokerrakebackpay) · [PokerCashedOut](#pokercashedout--post-pokercash_out) · [PokerRestored](#pokerrestored--post-pokerrestore)

---

## PokerWaitlistReserved — `POST /poker/waitlist/reserve`

The player joined a waitlist: the buy-in (with the rake the table will take) is set aside in the
entry's own account, so it can't be spent while the player waits. Tournament waitlists use it too.

| | |
| --- | --- |
| Operation | `20 PokerWaitlistReserved` |
| Reason | `10 WaitlistReserve`, fixed |
| Idempotency key | the caller's |
| Allowed flows | `player_available → player_in_waitlist` |

**Request:** `PlayerOperation` + `waitlist_entry_id`, `funds`.

**Rules:** `amount`: `player_available → player_in_waitlist(entry)`.

<!-- example:poker-waitlist-reserve -->

`POST /poker/waitlist/reserve`

```json
[
  {"player_id": 101, "idempotency_key": "wl-1:reserve", "waitlist_entry_id": "wl-1", "funds": {"money_type_id": 1, "currency_id": 978, "amount": 2000}}
]
```

**207** — receipt: `1 Posted`, journal entry **17**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **17** | 20 PokerWaitlistReserved | 10 WaitlistReserve | `wl-1:reserve` |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 22 | #1 player_available · p101 | #21 player_in_waitlist · p101 · wl-1 | 2000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 43 | 22 | #1 player_available · p101 | 6 | -2000 | 3500 |
| 44 | 22 | #21 player_in_waitlist · p101 · wl-1 | 1 | +2000 | 2000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 5500 → 3500 | 5 → 6 | Open |
| #21 player_in_waitlist · p101 · wl-1 | EUR | new → 2000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 3500,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 2000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "wl-1",
        "status_id": 1,
        "type_id": 2
      }
    ],
    "journal_entry_id": 17,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## PokerWaitlistReturned — `POST /poker/waitlist/return`

The player left or declined the waitlist (or logged out, or maintenance started): the **whole
entry** goes back to available and the entry closes.

| | |
| --- | --- |
| Operation | `21 PokerWaitlistReturned` |
| Reason | `11 WaitlistReturn`, fixed |
| Idempotency key | the caller's |
| Allowed flows | `player_in_waitlist → player_available` |

**Request:** `PlayerOperation` + `money_config`, `waitlist_entry_id`.

**Rules** — on the locked balances: the entry's balance: `player_in_waitlist(entry) →
player_available`; the entry closes.

**Refused when** the entry is already closed (`PreconditionFailed`, "waitlist entry: already closed").

<!-- example:poker-waitlist-return -->

`POST /poker/waitlist/return`

```json
[
  {"player_id": 101, "idempotency_key": "wl-1:return", "money_config": {"money_type_id": 1, "currency_id": 978}, "waitlist_entry_id": "wl-1"}
]
```

**207** — receipt: `1 Posted`, journal entry **18**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **18** | 21 PokerWaitlistReturned | 11 WaitlistReturn | `wl-1:return` |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 23 | #21 player_in_waitlist · p101 · wl-1 | #1 player_available · p101 | 2000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 45 | 23 | #21 player_in_waitlist · p101 · wl-1 | 2 | -2000 | 0 |
| 46 | 23 | #1 player_available · p101 | 7 | +2000 | 5500 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 3500 → 5500 | 6 → 7 | Open |
| #21 player_in_waitlist · p101 · wl-1 | EUR | 2000 → 0 | 1 → 2 | Open → **Closed** |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 5500,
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
        "ref": "wl-1",
        "status_id": 2,
        "type_id": 2
      }
    ],
    "journal_entry_id": 18,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## PokerBoughtIn — `POST /poker/buy_in`

Chips onto a table. Two ways:

- **from available** — a buy-in, rebuy or auto-rebuy;
- **from a waitlist entry** (`waitlist_entry_id`) — seating a waitlisted player: the entry pays the
  chips, what it holds above them goes back to available, what it lacks comes from available, and
  the entry closes. (The rejoin rule can make the chips differ from what the entry holds.)

| | |
| --- | --- |
| Operation | `22 PokerBoughtIn` |
| Reason | the caller's: `12 BuyIn`, `13 Rebuy` or `14 AutoRebuy` |
| Idempotency key | the caller's |
| Links | `GameSession` (the table) |
| Allowed flows | `player_available → player_in_play` · `player_in_waitlist → player_in_play` · `player_in_waitlist → player_available` |

**Request:** `PlayerOperationWithReason` + `table_id`, `funds` (the chips), `waitlist_entry_id`
(optional).

**Rules — from available:** `chips`: `player_available → player_in_play(table)`.

**Rules — from a waitlist entry**, on the locked balances:

1. `used = min(entry, chips)`: `player_in_waitlist(entry) → player_in_play(table)`.
2. `entry − used`: `player_in_waitlist(entry) → player_available`.
3. `chips − used`: `player_available → player_in_play(table)`.
4. The entry closes.

**Refused when** the entry is already closed (`PreconditionFailed`); available can't cover what the
entry lacks (`InsufficientFunds`).

**Example — from available.** Alice sits at table 7 with €30.

<!-- example:poker-buy-in -->

`POST /poker/buy_in`

```json
[
  {"player_id": 101, "idempotency_key": "table-7:101:buy-in-1", "reason_id": 12, "table_id": "table-7", "funds": {"money_type_id": 1, "currency_id": 978, "amount": 3000}}
]
```

**207** — receipt: `1 Posted`, journal entry **19**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **19** | 22 PokerBoughtIn | 12 BuyIn | `table-7:101:buy-in-1` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 19 | 3 game_session | table-7 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 24 | #1 player_available · p101 | #22 player_in_play · p101 · table-7 | 3000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 47 | 24 | #1 player_available · p101 | 8 | -3000 | 2500 |
| 48 | 24 | #22 player_in_play · p101 · table-7 | 1 | +3000 | 3000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 5500 → 2500 | 7 → 8 | Open |
| #22 player_in_play · p101 · table-7 | EUR | new → 3000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 2500,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 3000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "table-7",
        "status_id": 1,
        "type_id": 3
      }
    ],
    "journal_entry_id": 19,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — from a waitlist entry.** Bob waited with €25 in `wl-2` and is seated with €20 of chips:
€20 to the table, €5 back, the entry closed.

<!-- example:poker-buy-in-waitlist -->

`POST /poker/buy_in`

```json
[
  {"player_id": 102, "idempotency_key": "table-7:102:seat", "reason_id": 12, "table_id": "table-7", "funds": {"money_type_id": 1, "currency_id": 978, "amount": 2000}, "waitlist_entry_id": "wl-2"}
]
```

**207** — receipt: `1 Posted`, journal entry **21**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **21** | 22 PokerBoughtIn | 12 BuyIn | `table-7:102:seat` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 21 | 3 game_session | table-7 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 26 | #23 player_in_waitlist · p102 · wl-2 | #24 player_in_play · p102 · table-7 | 2000 |
| 27 | #23 player_in_waitlist · p102 · wl-2 | #6 player_available · p102 | 500 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 51 | 26 | #23 player_in_waitlist · p102 · wl-2 | 2 | -2000 | 500 |
| 52 | 26 | #24 player_in_play · p102 · table-7 | 1 | +2000 | 2000 |
| 53 | 27 | #23 player_in_waitlist · p102 · wl-2 | 3 | -500 | 0 |
| 54 | 27 | #6 player_available · p102 | 6 | +500 | 1000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #6 player_available · p102 | EUR | 500 → 1000 | 5 → 6 | Open |
| #23 player_in_waitlist · p102 · wl-2 | EUR | 2500 → 0 | 1 → 3 | Open → **Closed** |
| #24 player_in_play · p102 · table-7 | EUR | new → 2000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 1000,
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
        "ref": "wl-2",
        "status_id": 2,
        "type_id": 2
      },
      {
        "balance": 2000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "table-7",
        "status_id": 1,
        "type_id": 3
      }
    ],
    "journal_entry_id": 21,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## PokerHandNetsSettled — `POST /poker/hand_nets/settle`

One finished hand, as the game server reports it today: the hand's rake, every player's **net**
result after rake, and every player's **participation** in the rake. One entry per hand.

| | |
| --- | --- |
| Operation | `27 PokerHandNetsSettled` |
| Reason | the caller's: `16 WinLoss` or `24 ShowdownWinLoss` (a finalization is a player's `left_table`) |
| Idempotency key | the caller's: the game server sends `hand:<table_id>:<hand_id>` |
| Links | `GameSession` (the table), `GameRound` (the hand) |
| Allowed flows | `player_in_play → player_in_play` · `player_in_play → house_rake` · `house_rake_points_issuer → player_rake_points` |

**Request:** `Operation` + `table_id`, `hand_id`, `rake` (`FundsOrZero`, whole cents, as the pots
were raked), `reason_id`, `players`: a list of

| Field | Type | |
| --- | --- | --- |
| `player_id` | `PlayerId` | |
| `net` | `SignedFunds` | the result after rake: negative lost, positive won, in the rake's money config |
| `participation` | `RakePoints` | the player's share of the rake, as a weight (the game server's rake double × 1,000,000, rounded) |
| `left_table` | bool | the player left with this hand: their table account closes if the hand empties it |

**Rules:**

1. The nets must balance the rake: `Σ nets + rake = 0`.
2. **Losers pay winners, then the rake**, in the order the players are listed: each loser's chips go
   to the first winner still owed, then the next; the rake is the last "winner". So no table
   account dips below zero inside the entry, and the house gets exactly the rake.
   Each payment is `player_in_play(loser) → player_in_play(winner)` or `→ house_rake(shard)`.
3. **Rake points** (below): `rake × 1,000,000` points, split by `participation`,
   `house_rake_points_issuer(shard) → player_rake_points(player)`.
4. The shard is the hand's: `hash(hand_id) mod 16`.
5. A player with `left_table` whose table account ends at 0 has it closed.

**Refused when** (`Invalid`): no players; a player listed twice; a net in another money config than
the rake; the nets don't balance the rake; rake without any participation; a money type that is
never raked (the ledger's counters). A loser short of chips is `InsufficientFunds`.

**Example — a hand.** Alice loses €5, Bob wins €4.50, the house rakes €0.50. Alice's participation
is 300000 and Bob's 200000 (60% and 40%): of the 50,000,000 points the hand issues, Alice gets
30,000,000 and Bob 20,000,000. The hand lands on shard 5.

<!-- example:poker-hand -->

`POST /poker/hand_nets/settle`

```json
[
  {"idempotency_key": "hand:table-7:1001", "table_id": "table-7", "hand_id": "1001", "rake": {"money_type_id": 1, "currency_id": 978, "amount": 50}, "reason_id": 16, "players": [{"player_id": 101, "net": {"money_type_id": 1, "currency_id": 978, "amount": -500}, "participation": 300000, "left_table": false}, {"player_id": 102, "net": {"money_type_id": 1, "currency_id": 978, "amount": 450}, "participation": 200000, "left_table": false}]}
]
```

**207** — receipt: `1 Posted`, journal entry **22**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **22** | 27 PokerHandNetsSettled | 16 WinLoss | `hand:table-7:1001` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 22 | 3 game_session | table-7 |
| 22 | 4 game_round | 1001 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 28 | #22 player_in_play · p101 · table-7 | #24 player_in_play · p102 · table-7 | 450 |
| 29 | #22 player_in_play · p101 · table-7 | #25 house_rake · shard 5 | 50 |
| 30 | #28 house_rake_points_issuer · shard 5 | #26 player_rake_points · p101 | 30000000 |
| 31 | #28 house_rake_points_issuer · shard 5 | #27 player_rake_points · p102 | 20000000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 55 | 28 | #22 player_in_play · p101 · table-7 | 2 | -450 | 2550 |
| 56 | 28 | #24 player_in_play · p102 · table-7 | 2 | +450 | 2450 |
| 57 | 29 | #22 player_in_play · p101 · table-7 | 3 | -50 | 2500 |
| 58 | 29 | #25 house_rake · shard 5 | 1 | +50 | 50 |
| 59 | 30 | #28 house_rake_points_issuer · shard 5 | 1 | -30000000 | -30000000 |
| 60 | 30 | #26 player_rake_points · p101 | 1 | +30000000 | 30000000 |
| 61 | 31 | #28 house_rake_points_issuer · shard 5 | 2 | -20000000 | -50000000 |
| 62 | 31 | #27 player_rake_points · p102 | 1 | +20000000 | 20000000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #22 player_in_play · p101 · table-7 | EUR | 3000 → 2500 | 1 → 3 | Open |
| #24 player_in_play · p102 · table-7 | EUR | 2000 → 2450 | 1 → 2 | Open |
| #25 house_rake · shard 5 | EUR | new → 50 | 1 | Open |
| #26 player_rake_points · p101 | points EUR | new → 30000000 | 1 | Open |
| #27 player_rake_points · p102 | points EUR | new → 20000000 | 1 | Open |
| #28 house_rake_points_issuer · shard 5 | points EUR | new → -50000000 | 2 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 2500,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "table-7",
        "status_id": 1,
        "type_id": 3
      },
      {
        "balance": 2450,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "table-7",
        "status_id": 1,
        "type_id": 3
      },
      {
        "balance": 50,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "5",
        "status_id": 1,
        "type_id": 40
      },
      {
        "balance": 30000000,
        "currency_id": 978,
        "money_type_id": 1003,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 27
      },
      {
        "balance": 20000000,
        "currency_id": 978,
        "money_type_id": 1003,
        "owner_id": 102,
        "ref": "",
        "status_id": 1,
        "type_id": 27
      },
      {
        "balance": -50000000,
        "currency_id": 978,
        "money_type_id": 1003,
        "owner_id": 0,
        "ref": "5",
        "status_id": 1,
        "type_id": 28
      }
    ],
    "journal_entry_id": 22,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — a player leaves with the hand.** Alice loses her last €25 (`left_table: true`): her table
account ends at 0 and closes in the same entry. This hand lands on shard 12.

<!-- example:poker-hand-leave -->

`POST /poker/hand_nets/settle`

```json
[
  {"idempotency_key": "hand:table-7:1002", "table_id": "table-7", "hand_id": "1002", "rake": {"money_type_id": 1, "currency_id": 978, "amount": 50}, "reason_id": 16, "players": [{"player_id": 101, "net": {"money_type_id": 1, "currency_id": 978, "amount": -2500}, "participation": 1, "left_table": true}, {"player_id": 102, "net": {"money_type_id": 1, "currency_id": 978, "amount": 2450}, "participation": 1, "left_table": false}]}
]
```

**207** — receipt: `1 Posted`, journal entry **25**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **25** | 27 PokerHandNetsSettled | 16 WinLoss | `hand:table-7:1002` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 25 | 3 game_session | table-7 |
| 25 | 4 game_round | 1002 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 34 | #22 player_in_play · p101 · table-7 | #24 player_in_play · p102 · table-7 | 2450 |
| 35 | #22 player_in_play · p101 · table-7 | #30 house_rake · shard 12 | 50 |
| 36 | #31 house_rake_points_issuer · shard 12 | #26 player_rake_points · p101 | 25000000 |
| 37 | #31 house_rake_points_issuer · shard 12 | #27 player_rake_points · p102 | 25000000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 67 | 34 | #22 player_in_play · p101 · table-7 | 4 | -2450 | 50 |
| 68 | 34 | #24 player_in_play · p102 · table-7 | 4 | +2450 | 3900 |
| 69 | 35 | #22 player_in_play · p101 · table-7 | 5 | -50 | 0 |
| 70 | 35 | #30 house_rake · shard 12 | 1 | +50 | 50 |
| 71 | 36 | #31 house_rake_points_issuer · shard 12 | 1 | -25000000 | -25000000 |
| 72 | 36 | #26 player_rake_points · p101 | 2 | +25000000 | 55000000 |
| 73 | 37 | #31 house_rake_points_issuer · shard 12 | 2 | -25000000 | -50000000 |
| 74 | 37 | #27 player_rake_points · p102 | 2 | +25000000 | 45000000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #22 player_in_play · p101 · table-7 | EUR | 2500 → 0 | 3 → 5 | Open → **Closed** |
| #24 player_in_play · p102 · table-7 | EUR | 1450 → 3900 | 3 → 4 | Open |
| #26 player_rake_points · p101 | points EUR | 30000000 → 55000000 | 1 → 2 | Open |
| #27 player_rake_points · p102 | points EUR | 20000000 → 45000000 | 1 → 2 | Open |
| #30 house_rake · shard 12 | EUR | new → 50 | 1 | Open |
| #31 house_rake_points_issuer · shard 12 | points EUR | new → -50000000 | 2 | Open |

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
        "ref": "table-7",
        "status_id": 2,
        "type_id": 3
      },
      {
        "balance": 3900,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "table-7",
        "status_id": 1,
        "type_id": 3
      },
      {
        "balance": 50,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "12",
        "status_id": 1,
        "type_id": 40
      },
      {
        "balance": 55000000,
        "currency_id": 978,
        "money_type_id": 1003,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 27
      },
      {
        "balance": 45000000,
        "currency_id": 978,
        "money_type_id": 1003,
        "owner_id": 102,
        "ref": "",
        "status_id": 1,
        "type_id": 27
      },
      {
        "balance": -50000000,
        "currency_id": 978,
        "money_type_id": 1003,
        "owner_id": 0,
        "ref": "12",
        "status_id": 1,
        "type_id": 28
      }
    ],
    "journal_entry_id": 25,
    "result": 1
  }
]
```

</details>

<!-- /example -->

### Rake points

Rake is money and is booked in whole cents. **Participation rake** — each player's share of a hand's
rake, the base of rakeback, deposit and referral bonuses — is fractional. The ledger keeps it
**exactly**, in points: 1 cent of rake = 1,000,000 points, in the raked money type's
`RakePoints…` money type (EUR real money → `RakePointsRealMoney` EUR).

- A hand with rake `R` issues exactly `R × 1,000,000` points, split between the players by their
  `participation` weights with the **largest remainder** method: every point goes to someone, none is
  invented.
- The points come from `house_rake_points_issuer`, sharded like `house_rake`. Invariant **I11**
  checks per currency that the points issued equal `house_rake × 1,000,000`.
- Points only grow. Rakeback and bonuses read a player's points and pay money rounded once, when
  they pay (a [rakeback](#pokerrakebackpaid--post-pokerrakebackpay) is a separate operation).

### PokerHandSettled — no endpoint yet

`23 PokerHandSettled` books a hand **pot by pot**: each pot's rake from its contributors pro rata,
each contributor's chips to the pot's winners by share, odd chips by largest remainder (ties to the
earlier seat clockwise from the button); each transfer carries its pot in `group_ref`, and the
result must reproduce the game server's reported nets and rake exactly. Same flows and key as
`PokerHandNetsSettled`.

**Decided target:** the game server sends each player-to-player transfer and each player's rake, the
ledger checks that they balance and books them as they are (the real path of the money is then on
record — chip dumping, disputes); `PokerHandNetsSettled` retires then. Until the game server sends
them, this operation has no endpoint.

---

## PokerRakebackPaid — `POST /poker/rakeback/pay`

Part of the rake returned to the player, from the house's rakeback budget, to available (spin
games) or to the player's chips at a table.

| | |
| --- | --- |
| Operation | `26 PokerRakebackPaid` |
| Reason | `18 Rakeback`, fixed |
| Idempotency key | the caller's |
| Links | `GameSession` when paid to a table |
| Allowed flows | `house_rakeback_expense → player_available` · `house_rakeback_expense → player_in_play` |

**Request:** `PlayerOperation` + `funds`, `table_id` (optional: pay to the chips at this table).

**Rules:** `amount`: `house_rakeback_expense → player_available` or `→ player_in_play(table)`.

**Refused when** the table account is closed (`AccountClosed`,
[example](corrections-and-refusals.md#accountclosed)).

<!-- example:poker-rakeback -->

`POST /poker/rakeback/pay`

```json
[
  {"player_id": 101, "idempotency_key": "rakeback-2026-12-14-101", "funds": {"money_type_id": 1, "currency_id": 978, "amount": 30}}
]
```

**207** — receipt: `1 Posted`, journal entry **23**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **23** | 26 PokerRakebackPaid | 18 Rakeback | `rakeback-2026-12-14-101` |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 32 | #29 house_rakeback_expense · shard 25 | #1 player_available · p101 | 30 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 63 | 32 | #29 house_rakeback_expense · shard 25 | 1 | -30 | -30 |
| 64 | 32 | #1 player_available · p101 | 9 | +30 | 2530 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 2500 → 2530 | 8 → 9 | Open |
| #29 house_rakeback_expense · shard 25 | EUR | new → -30 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 2530,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -30,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "25",
        "status_id": 1,
        "type_id": 51
      }
    ],
    "journal_entry_id": 23,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## PokerCashedOut — `POST /poker/cash_out`

Chips off a table, back to available: **all of them** (the player leaves; the table account closes)
or **part** (`funds`; the account closes if that empties it).

| | |
| --- | --- |
| Operation | `24 PokerCashedOut` |
| Reason | the caller's: `15 Cashout`, or `3 LogicErrorRestore` after a game-server logic error |
| Idempotency key | the caller's |
| Links | `GameSession` |
| Allowed flows | `player_in_play → player_available` |

**Request:** `PlayerOperationWithReason` + `table_id`, `money_config`, `funds` (optional: absent =
every chip).

**Rules — all:** on the locked balances, the table's balance `player_in_play(table) →
player_available`; the table account closes. An empty table moves nothing: `NothingToPost`, and the
account closes all the same.

**Rules — part:** `amount`: `player_in_play(table) → player_available`; when the amount was the whole
stack, the table account closes.

**Refused when** `funds` is in another money config than `money_config` (`Invalid`); cashing out all
from a closed table (`PreconditionFailed`, "table: already closed"); more than the stack
(`InsufficientFunds`).

**Example — part.** Bob takes €10 off table 7 and keeps playing.

<!-- example:poker-cash-out-part -->

`POST /poker/cash_out`

```json
[
  {"player_id": 102, "idempotency_key": "table-7:102:cash-out-1", "reason_id": 15, "table_id": "table-7", "money_config": {"money_type_id": 1, "currency_id": 978}, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 1000}}
]
```

**207** — receipt: `1 Posted`, journal entry **24**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **24** | 24 PokerCashedOut | 15 Cashout | `table-7:102:cash-out-1` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 24 | 3 game_session | table-7 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 33 | #24 player_in_play · p102 · table-7 | #6 player_available · p102 | 1000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 65 | 33 | #24 player_in_play · p102 · table-7 | 3 | -1000 | 1450 |
| 66 | 33 | #6 player_available · p102 | 7 | +1000 | 2000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #6 player_available · p102 | EUR | 1000 → 2000 | 6 → 7 | Open |
| #24 player_in_play · p102 · table-7 | EUR | 2450 → 1450 | 2 → 3 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 2000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 1450,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "table-7",
        "status_id": 1,
        "type_id": 3
      }
    ],
    "journal_entry_id": 24,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — all.** Bob leaves table 7 with his €39.

<!-- example:poker-cash-out-all -->

`POST /poker/cash_out`

```json
[
  {"player_id": 102, "idempotency_key": "table-7:102:leave", "reason_id": 15, "table_id": "table-7", "money_config": {"money_type_id": 1, "currency_id": 978}}
]
```

**207** — receipt: `1 Posted`, journal entry **26**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **26** | 24 PokerCashedOut | 15 Cashout | `table-7:102:leave` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 26 | 3 game_session | table-7 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 38 | #24 player_in_play · p102 · table-7 | #6 player_available · p102 | 3900 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 75 | 38 | #24 player_in_play · p102 · table-7 | 5 | -3900 | 0 |
| 76 | 38 | #6 player_available · p102 | 8 | +3900 | 5900 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #6 player_available · p102 | EUR | 2000 → 5900 | 7 → 8 | Open |
| #24 player_in_play · p102 · table-7 | EUR | 3900 → 0 | 4 → 5 | Open → **Closed** |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 5900,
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
        "ref": "table-7",
        "status_id": 2,
        "type_id": 3
      }
    ],
    "journal_entry_id": 26,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## PokerRestored — `POST /poker/restore`

After a game-server crash, the maintenance run returns money left hanging — on a table or in a
waitlist entry — to available, and closes the account.

| | |
| --- | --- |
| Operation | `25 PokerRestored` |
| Reason | `4 MaintenanceRestore`, fixed |
| Idempotency key | `restore:<restore_run_id>:<the account's digest>` — once per run and account |
| Links | `RestoreRun` |
| Allowed flows | `player_in_play → player_available` · `player_in_waitlist → player_available` |

**Request:** `player_id`, `money_config`, `kind` (`HangingMoney`: 1 Table, 2 WaitlistEntry), `ref`
(the table or the entry), `restore_run_id`.

**Rules** — on the locked balances: the account's balance → `player_available`; it closes.

**Refused when** the account is already closed (`PreconditionFailed`, "hanging money: already closed").

**Example.** Carol sat at table 9 with €15 (an earlier step); the table crashed.

<!-- example:poker-restore -->

`POST /poker/restore`

```json
[
  {"player_id": 103, "money_config": {"money_type_id": 1, "currency_id": 978}, "kind": 1, "ref": "table-9", "restore_run_id": "restore-2026-12-14"}
]
```

**207** — receipt: `1 Posted`, journal entry **28**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **28** | 25 PokerRestored | 4 MaintenanceRestore | `restore:restore-2026-12-14:6926c1f609715128` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 28 | 9 restore_run | restore-2026-12-14 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 40 | #32 player_in_play · p103 · table-9 | #10 player_available · p103 | 1500 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 79 | 40 | #32 player_in_play · p103 · table-9 | 2 | -1500 | 0 |
| 80 | 40 | #10 player_available · p103 | 4 | +1500 | 17000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #10 player_available · p103 | EUR | 15500 → 17000 | 3 → 4 | Open |
| #32 player_in_play · p103 · table-9 | EUR | 1500 → 0 | 1 → 2 | Open → **Closed** |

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
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 103,
        "ref": "table-9",
        "status_id": 2,
        "type_id": 3
      }
    ],
    "journal_entry_id": 28,
    "result": 1
  }
]
```

</details>

<!-- /example -->
