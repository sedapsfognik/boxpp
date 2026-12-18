# The catalogue

[← How the ledger works](1-how-the-ledger-works.md) · [Operations →](3-operations/README.md)

Everything the ledger knows by name: the kinds of money, the amounts and ids on the wire, and the
**chart of accounts** — every account type, who owns it, what its ref names and whether it may go
negative. The numbers are fixed forever: a retired number is never reused.

- [Money](#money): [money types](#money-types), [currencies](#currencies), [funds and money configs](#funds-and-money-configs)
- [Amounts](#amounts)
- [Ids and text](#ids-and-text)
- [Owner types](#owner-types)
- [Account ref types](#account-ref-types)
- [Link types](#link-types)
- [Account types](#account-types): [player money](#player-money) · [casino bonus counters](#casino-bonus-counters) · [rake points](#rake-points) · [tournaments](#tournaments) · [house income](#house-income) · [house expenses](#house-expenses) · [counterparties and operations](#counterparties-and-operations)
- [Account status](#account-status)
- [Posting results](#posting-results)
- [Reasons](#reasons)
- [Smaller enums](#smaller-enums): payment providers, confiscated-from, hanging money, casino bonus state

## Money

### Money types

What kind of money an account holds (`MoneyType`). 1–5 are the platform's; from 1000 up are the
ledger's own **counters**, which are never money and never leave their own accounts.

| # | Money type | Is | Example |
| --- | --- | --- | --- |
| 1 | `RealMoney` | real money, withdrawable | Alice's euros |
| 2 | `PlayMoney` | play money | Henry's 1,000,000 play-money grant |
| 3 | `TournamentMoney` | the platform's tournament money | |
| 4 | `TournamentChips` | chips inside one tournament, issued by its chip issuer and burned when the player leaves | Alice's 10,000 chips in T-100 |
| 5 | `Token` | tokens | |
| 1001 | `Allowance` | what a casino bonus may still pay out as real money (counter) | `bonus_allowance` of bonus-e1: 50000 |
| 1002 | `BonusSlot` | 1 while a casino bonus is live (counter) | `bonus_live_slot`: 1 |
| 1003 | `RakePointsRealMoney` | participation rake in points, 1,000,000 per cent of real money (counter) | `player_rake_points`: 30000000 = 30 cents |
| 1004–1007 | `RakePointsPlayMoney`, `RakePointsTournamentMoney`, `RakePointsTournamentChips`, `RakePointsToken` | the same for the other raked money types | |

1000 (`Wager`) is retired.

### Currencies

A currency (`Currency`) is its **ISO 4217 numeric code**; the platform's currencies that ISO has no
code for get the ledger's own numbers from 2001.

| # | Currency | | # | Currency |
| --- | --- | --- | --- | --- |
| 32 | ARS | | 980 | UAH |
| 398 | KZT | | 986 | BRL |
| 826 | GBP | | 2001 | TournamentChip |
| 840 | USD | | 2002 | PlayMoneyChip |
| 860 | UZS | | 2003 | CastaCoin |
| 978 | EUR | | 2004 | USDT |

There is no "no currency": every amount and every account has one.

### Funds and money configs

A money type never travels without its currency, and an amount never without both. On the wire:

| Model | Fields | Amount may be | Used for | Example |
| --- | --- | --- | --- | --- |
| `MoneyConfig` | `money_type_id`, `currency_id` | — | a kind of money without an amount: "all of it" | `{"money_type_id": 1, "currency_id": 978}` |
| `Funds` | + `amount` | ≥ 1 | almost every amount | `{"money_type_id": 1, "currency_id": 978, "amount": 10000}` = €100 |
| `FundsOrZero` | + `amount` | ≥ 0 | a freeroll buy-in, a lost round's win, a rake not paid | `"amount": 0` |
| `SignedFunds` | + `amount` | any | a poker player's net result (negative: lost) | `"amount": -500` |
| `FundsChange` | + `amount` | any but 0 | a staff adjustment or payroll: positive gives, negative takes | `"amount": -200` |

A request with several amounts (a withdrawal's fee, a tournament's buy-in and fee) carries each as
its own `Funds`, and they must share the money config the operation expects, or it is `Invalid`.

## Amounts

| Type | Range | Is |
| --- | --- | --- |
| `Cents` | any 64-bit integer | a balance, a result; minor units of its money type (cents, chips, points) |
| `PositiveCents` | ≥ 1 | an amount that moves one way; the direction is the operation's, never the sign |
| `CentsOrZero` | ≥ 0 | a one-way amount that may be 0 |
| `NonZeroCents` | ≠ 0 | a change either way |
| `RakePoints` | ≥ 0 | a player's participation weight in a hand, in millionths of a cent |

Money is never a floating-point number: the ledger only adds and subtracts whole minor units, and
refuses (`Invalid`) any sum that would overflow.

## Ids and text

| Type | Is | Limits | Example |
| --- | --- | --- | --- |
| `PlayerId` | a player | ≥ 1 | `101` |
| `ExternalRefId` | any id from outside the ledger: a table, a waitlist entry, a tournament, a session, a bonus, a campaign, a round, a callback, an aggregator, a restore run | 1–64 characters | `table-7`, `bonus-e1`, `evo-tx-1` |
| `uuid` | a payment transaction (deposits, withdrawals, casino deposit reservations) | a uuid | `00000000-0000-4000-8000-000000000001` |
| `IdempotencyKey` | the caller's key for one event | 1–128 characters | `p2p-bob-carol-1` |
| `Actor` | the staff member behind a manual operation | 1–64 characters | `anna.ops` |
| `Comment` | why, in their words | 1–1024 characters | `Ticket 5521: missed tournament prize` |
| `CountryCode` | a tax country | ISO 3166-1 alpha-2 | `BR` |
| `JournalEntryId`, `AccountId`, `TransferId` | the database's row ids | ≥ 1 | `67` |
| `AccountRef` | an account's ref | 0–64 characters (empty when the type takes none) | `Skrill`, `table-7`, `5` |
| `LinkRef` | what a link points at | 1–128 characters | a uuid, `round-1` |

Refs and keys compare byte by byte: `Table-7` and `table-7` are different tables.

## Owner types

Who owns an account (`OwnerType`). The account's `owner_id` is the player for `Player` and 0 for
everyone else; an account built otherwise is refused.

| # | Owner type | owner_id | Owns |
| --- | --- | --- | --- |
| 1 | `Player` | the player's id | every player account and the player's casino bonus counters |
| 2 | `House` | 0 | income, expenses, the counterparts of corrections and conversions |
| 3 | `External` | 0 | counterparties: payment providers, casino aggregators, tax authorities |
| 4 | `Pool` | 0 | a tournament: its prize pool (the participants' money, not the house's) and its chip issuer |

## Account ref types

What an account's ref names, for account types that keep one account per something
(`AccountRefType`). An account type with an account ref type requires a ref; one without takes
none. (A journal entry's links have refs too; what those name is their [link type](#link-types).)

| # | Account ref type | The ref is | Account types | In the story |
| --- | --- | --- | --- | --- |
| 1 | `GameSession` | a poker table or a tournament table (session) | `player_in_play` | `table-7`, `T-100-table-1` |
| 2 | `QueueEntry` | a waitlist entry, for a cash table or a tournament | `player_in_waitlist` | `wl-1`, `wl-T-100-102` |
| 3 | `Competition` | a tournament | `tournament_pool`, `tournament_chip_issuer` | `T-100` |
| 4 | `Counterparty` | a payment provider's name and the shard, `<provider>:<shard>`; for a casino aggregator, its id and the shard, `<aggregator_id>:<shard>` (shards `0`…`63`) | `psp_clearing`, `casino_aggregator_clearing`, `house_psp_fee_expense` | `Skrill:12`, `evo:7` |
| 5 | `Campaign` | a promotional campaign | `house_bonus_expense` | `welcome-2026`, `welcome-v2` |
| 6 | `Bonus` | one casino bonus (before activation, the qualifying deposit's uuid) | `player_bonus_deposit`, `player_bonus_winnings`, `bonus_allowance`, `bonus_live` | `bonus-e1`, `00000000-0000-4000-8000-000000000011` |
| 7 | `Shard` | a slice of a busy house account: `0`…`15` for the rake, `0`…`63` for the rest | `house_rake`, `house_rake_points_issuer`, `house_fee_income`, `bonus_control_source`, `house_confiscation`, `house_bonus_forfeit`, the expense accounts without a campaign or provider (51–54, 56, 57), `house_fx_position`, `house_manual_adjustment`, `house_opening_balance` | `5`, `12`, `41` |
| 8 | `PaymentTransaction` | a payment transaction's uuid | `player_deposit_hold`, `player_withheld` | `00000000-0000-4000-8000-000000000002`, `00000000-0000-4000-8000-000000000007` |
| 9 | `Country` | a tax country and the shard, `<country>:<shard>` | `tax_payable` | `BR:17` |

**Shards.** Every poker hand posts its rake to one of 16 `house_rake` accounts (and its rake points
to the matching `house_rake_points_issuer`), chosen from the hand's id, so that thousands of hands a
second don't queue on one row. The same hand always lands on the same shard; the house's rake is
the sum of the 16. `house_fee_income` takes a shard too, always `0` today.

Casino rounds do the same with the aggregator's clearing account: each round books to one of 64
`casino_aggregator_clearing` accounts of its aggregator (ref `<aggregator_id>:<shard>`), chosen from
the round's id, so the round's bet, win and rollback meet on one account and callbacks don't queue on
one row. Measured on one PostgreSQL with 8 cores, one row took about 900 bets a second whatever the
load; 64 took about 6700, where the database's CPU became the limit.

Every other house account a player's posting books to is sharded the same way, 64 per money config,
by **the player**: the fee a player pays (`house_fee_income`), the bonus counters' counterpart
(`bonus_control_source`), what is confiscated or forfeited, tax withheld (`tax_payable`, ref
`<country>:<shard>`), and the house's expenses, corrections, FX position and opening balances. A
player's postings and their reversals meet on the player's shard, so a shard only goes where its
type may go (a refund takes back from the shard the fee went to). What no player posts takes
another key: a closed tournament's rest and its overlay go to the tournament's shard, a provider's
fee the house absorbs to its transaction's (as its clearing account), an opening balance to the
opened account's owner's. On DigitalOcean's managed PostgreSQL a posting holds its accounts' locks
for a dozen network round trips, so any one row takes a few dozen postings a second: every
single-row house account a common operation touched was the next limit once the clearing accounts
were sharded.

Payments do the same with the provider's clearing account: each payment books to one of 64
`psp_clearing` accounts of its provider (ref `<provider>:<shard>`), chosen from the payment's
transaction uuid, so everything that happens to one transaction (a deposit and its chargeback, a
held deposit and its refund, a withdrawal's payout) meets on one account. On DigitalOcean's managed
PostgreSQL, where a posting holds its locks for a dozen network round trips, deposits spread over
20 providers peaked at about 170 a second with one account per provider, the database's CPU at 10%.

**The counts are rules of the chart, not settings**: 16 for `house_rake` and
`house_rake_points_issuer` (always the same, a hand's rake and its points share a shard), 64 for
the clearing accounts and every house account sharded by player, 1 for every other type (`chart::getShardCount`). A count decides which
account a request books to, so it is part of the rule: changed at runtime, a retried request would
book to another shard and be refused as a conflict (its request differs from the first), a round's
win could miss its bet's shard, and two instances could disagree. A count changes only with the
code, reviewed like any rule. Shards beyond a lowered count keep their balance and still count in
the sum, which is always over every account of the type (and aggregator).

## Link types

What a journal entry's link points at outside the ledger (`LinkType`). Links make the history
searchable from the outside: every entry of a payment, of a table, of a round.

| # | Link type | Points at | Set by |
| --- | --- | --- | --- |
| 1 | `PaymentTransaction` | the payment transaction's uuid | every payment, casino deposit reservations and activations |
| 2 | `PaymentTransactionState` | the platform's payment state row, when the caller sends it | payments with `state_row_id` |
| 3 | `GameSession` | the table | poker buy-in, cash-out, hands, rakeback and promo credits to a table |
| 4 | `GameRound` | the poker hand or the casino round | hands, casino bets, wins, rollbacks |
| 5 | `Competition` | the tournament | every tournament operation |
| 6 | `AggregatorTx` | the casino aggregator's callback id | casino bets, wins, rollbacks (one per target) |
| 7 | `ProviderTx` | the provider's own transaction id, when the caller knows it | payments with `provider_tx_id` |
| 8 | `Bonus` | the casino bonus | everything on a casino bonus |
| 9 | `RestoreRun` | the maintenance run that restored money | poker restore |
| 10 | `Campaign` | the promotional campaign | promo credits, bonus settlements |
| 11 | `JournalEntry` | another entry this one acts on | casino rollbacks (each target's entry) |

## Account types

The chart of accounts (`AccountType`): 35 types. **Negative?** says whether the balance may go below
zero; for the others the ledger refuses any operation that would take them there
(`InsufficientFunds`). **Moved by** lists the operations whose allowed flows include the type.

| # | Account type | Owner | Ref | Negative? |
| --- | --- | --- | --- | --- |
| 1 | `player_available` | Player | — | no |
| 2 | `player_in_waitlist` | Player | QueueEntry | no |
| 3 | `player_in_play` | Player | GameSession | no |
| 4 | `player_pending_withdrawal` | Player | — | no |
| 5 | `player_withheld` | Player | PaymentTransaction | no |
| 6 | `player_deposit_hold` | Player | PaymentTransaction | no |
| 8 | `player_bonus_deposit` | Player | Bonus | no |
| 9 | `player_debt` | Player | — | **yes** |
| 10 | `player_bonus_winnings` | Player | Bonus | no |
| 23 | `bonus_allowance` | Player | Bonus | no |
| 24 | `bonus_control_source` | House | Shard | **yes** |
| 25 | `bonus_live_slot` | Player | — | no |
| 26 | `bonus_live` | Player | Bonus | no |
| 27 | `player_rake_points` | Player | — | no |
| 28 | `house_rake_points_issuer` | House | Shard | **yes** |
| 30 | `tournament_pool` | Pool | Competition | no |
| 31 | `tournament_chip_issuer` | Pool | Competition | **yes** |
| 40 | `house_rake` | House | Shard | no |
| 41 | `house_fee_income` | House | Shard | **yes** |
| 42 | `house_confiscation` | House | Shard | no |
| 43 | `house_bonus_forfeit` | House | Shard | no |
| 50 | `house_bonus_expense` | House | Campaign | **yes** |
| 51 | `house_rakeback_expense` | House | Shard | **yes** |
| 52 | `house_payroll_expense` | House | Shard | **yes** |
| 53 | `house_compensation_expense` | House | Shard | **yes** |
| 54 | `house_overlay_expense` | House | Shard | **yes** |
| 55 | `house_psp_fee_expense` | House | Counterparty | **yes** |
| 56 | `house_bad_debt_expense` | House | Shard | **yes** |
| 57 | `house_managed_float` | House | Shard | **yes** |
| 70 | `psp_clearing` | External | Counterparty | **yes** |
| 71 | `casino_aggregator_clearing` | External | Counterparty | **yes** |
| 72 | `tax_payable` | External | Country | no |
| 73 | `house_fx_position` | House | Shard | **yes** |
| 74 | `house_manual_adjustment` | House | Shard | **yes** |
| 75 | `house_opening_balance` | House | Shard | **yes** |

Retired: 7 `PlayerBonusLocked`, 20–22 `BonusWagerRequired`, `BonusWagered`, `BonusWagerSource`
(the first casino bonus design).

### Player money

What a player owns. The player's **spendable balance is `player_available`**; everything else is
the player's too, but locked somewhere.

#### 1 `player_available`

Spendable and withdrawable money. Every credit to a player ends here unless something locks it.
One per player, money type and currency (Alice's euros and Alice's dollars are two). Never negative:
a payment the player can't afford is refused, and a debt goes to `player_debt` instead.
*Moved by* almost every operation. *Example:* `player_available · p101`, created by Alice's
first deposit.

#### 2 `player_in_waitlist`

A buy-in set aside while the player waits for a seat, one per waitlist entry (cash table or
tournament). Closed when the entry ends: seated, left, or restored. *Moved by* `PokerWaitlistReserved`,
`PokerWaitlistReturned`, `PokerBoughtIn`, `TournamentBoughtIn`, `PokerRestored`. *Example:*
`player_in_waitlist · p101 · wl-1`.

#### 3 `player_in_play`

Money (or tournament chips) brought into a game and not yet taken out, one per table or tournament
session. For poker: the player's stack as of the last finished hand. Closed when the player leaves
the table. *Moved by* poker buy-in, hands, cash-out, rakeback and promo credits to a table, restore;
tournament buy-in (chips), cash-out, refund. *Examples:* `player_in_play · p101 · table-7` (EUR),
`player_in_play · p101 · T-100-table-1` (chips).

#### 4 `player_pending_withdrawal`

Money the player asked to withdraw, not yet paid out. One per player and money config, shared by
all the player's open withdrawals (a withdrawal's own transaction is on the entry's link, not on the
account). *Moved by* `WithdrawalRequested` (in), `WithdrawalPaid`, `WithdrawalReturned`,
`WithdrawalWithheld`, `FundsConfiscated` (out). *Example:* `player_pending_withdrawal · p101`.

#### 5 `player_withheld`

A withdrawal that PRM or risk declined: still the player's money, but neither playable nor
withdrawable; one per declined withdrawal (its transaction). Terminal: only a confiscation moves it
on. Player-facing totals leave it out; admin views show it as its own line. *Example:*
`player_withheld · p101 · 00000000-0000-4000-8000-000000000007`.

#### 6 `player_deposit_hold`

A deposit the provider approved but PRM holds for review, one per payment transaction. Released to
the player or refunded to the payer, and closed either way. *Example:*
`player_deposit_hold · p102 · 00000000-0000-4000-8000-000000000002`.

#### 8 `player_bonus_deposit`

The qualifying deposit a casino bonus locks: playable in the casino, not withdrawable. Keyed by the
deposit's uuid while it is reserved (`… · 00000000-0000-4000-8000-000000000011`), and by the bonus once the bonus activates
(`… · bonus-e1`); returned to available when the bonus settles. *Moved by* the casino bonus
operations and casino bets on a bonus. *Example:* `player_bonus_deposit · p105 · bonus-e1`.

#### 9 `player_debt`

What the player owes: a chargeback of money already spent, a casino rollback of spent winnings.
**Negative = owed.** Every deposit repays it first. One per player and money config, created (at 0)
by the player's first deposit. *Moved by* `DepositChargedBack`, `CasinoRolledBack` (out: the debt
grows), `DepositApproved`, `DepositReleased`, `DebtWrittenOff` (in: it shrinks). *Example:*
`player_debt · p102`: −7000 after Bob's chargeback, 0 after his next deposit.

#### 10 `player_bonus_winnings`

Real winnings held while a casino bonus is live: the player's money, playable in the casino, not
withdrawable until the bonus settles (then paid within the bonus's allowance, the rest forfeited).
*Example:* `player_bonus_winnings · p105 · bonus-e1`.

### Casino bonus counters

Not money: counters in the ledger's own money types (`Allowance`, `BonusSlot`), so that a bonus's
state is kept, locked and checked like a balance.

#### 23 `bonus_allowance`

What one casino bonus may still pay out as real money: its cash-out cap minus what it delivered
(money type `Allowance`). Opened at activation (fixed mode) or at settlement (freespin mode); every
payout within the cap takes from it. Closed when the bonus is cancelled. *Example:*
`bonus_allowance · p105 · bonus-e1`: 50000 → 37000 → 35000.

#### 24 `bonus_control_source`

The house-side counterpart of every allowance and live flag, per counter money type and currency,
sharded by player (64): minus the open allowances, minus the live flags. A player's bonus books to
the player's shard, so every casino bonus bet doesn't queue on one row. *Example:*
`bonus_control_source · shard 41` (allowance EUR), `bonus_control_source · shard 41` (slot EUR).

#### 25 `bonus_live_slot`

1 while the player has a live casino bonus in this currency, 0 otherwise (money type `BonusSlot`).
It is what enforces **one live bonus per player and currency**: an activation while it is 1 is
refused. *Example:* `bonus_live_slot · p105`.

#### 26 `bonus_live`

1 while this bonus is live (money type `BonusSlot`); closed when it settles. Its state, together
with the allowance's, is the bonus's state: live (1) → `Active`; closed with the allowance open →
`Completed`; closed with the allowance closed → `Cancelled`. *Example:*
`bonus_live · p105 · bonus-e1`.

### Rake points

#### 27 `player_rake_points`

The player's participation rake, exact, in points: millionths of a cent, in the raked money type's
`RakePoints…` money type. A counter, not money: the rake itself is in `house_rake`. Only grows;
rakeback, deposit and referral bonuses read it and pay money, rounded once, when they pay.
*Example:* `player_rake_points · p101`: 30000000 = 30 cents of rake attributed to Alice.

#### 28 `house_rake_points_issuer`

The counterpart of rake points, sharded like `house_rake`: minus every point issued. Invariant I11
holds it to exactly `house_rake` × 1,000,000 per currency. *Example:*
`house_rake_points_issuer · shard 5`: −50000000 next to `house_rake · shard 5`: 50.

### Tournaments

#### 30 `tournament_pool`

The prize pool, owner `Pool`: money owed to the participants, not house income. Buy-ins go in,
prizes and refunds go out; the house's overlay tops it up when a guaranteed prize is larger. Must be
0 when the tournament closes (its rest goes to `house_fee_income`). *Example:*
`tournament_pool · T-100`.

#### 31 `tournament_chip_issuer`

Issues the tournament's chips (money type `TournamentChips`): minus the chips in play. Chips come
from it at buy-in and go back to it (burned) when a player leaves or is refunded. Must be 0 when the
tournament closes. *Example:* `tournament_chip_issuer · T-100`: −20000 with two players seated.

### House income

#### 40 `house_rake`

Commission from player-versus-player games (poker rake), sharded 0–15. Who paid it is on each
transfer. Never negative.

#### 41 `house_fee_income`

Fees the house charges and keeps, other than rake: the tournament fee, the withdrawal fee, a closed
tournament pool's rest. Sharded (64): a fee to the shard of the player who paid it, a pool's rest to
the tournament's. A refund takes back from the player's shard, where the fee went. An account
booked before the sharding (shard `0`) keeps its balance and counts in the sum.

#### 42 `house_confiscation`

Money taken from players for good (`FundsConfiscated`), sharded by player (64).

#### 43 `house_bonus_forfeit`

Bonus money players lose: winnings of a cancelled bonus, wins on a dead bonus, winnings above the
cash-out cap, an old bonus's winnings given up to withdraw. Sharded by player (64).

### House expenses

Every expense account starts at 0 and goes negative as the house spends: the balance, read with
the opposite sign, is the cost. Each is sharded (64): by the player paid, by the tournament for an
overlay, by the transaction for a provider's fee (`<provider>:<shard>`, as its clearing account);
the cost is the sum of the shards.

| # | Account type | Ref | The house pays | Operation |
| --- | --- | --- | --- | --- |
| 50 | `house_bonus_expense` | the campaign | every promotional credit; the bonus money a casino bonus turns real | `PromoCredited`, `CasinoBonusSettled` |
| 51 | `house_rakeback_expense` | the player's shard | rakeback | `PokerRakebackPaid` |
| 52 | `house_payroll_expense` | the player's shard | pay for work (volunteers, employees) | `PayrollPaid` |
| 53 | `house_compensation_expense` | the player's shard | making good a problem the house caused | `CompensationPaid` |
| 54 | `house_overlay_expense` | the tournament's shard | what a guaranteed tournament prize lacks in the pool | `TournamentPrizeAwarded` |
| 55 | `house_psp_fee_expense` | the provider and the transaction's shard | payment-provider fees the house absorbs on deposits | `DepositApproved` with `house_absorbed_fee` |
| 56 | `house_bad_debt_expense` | the player's shard | player debt written off | `DebtWrittenOff` |
| 57 | `house_managed_float` | the player's shard | the source and sink of house-managed players' money | `ManagedToppedUp`, `ManagedFlushed` |

### Counterparties and operations

#### 70 `psp_clearing`

Money in transit with a payment service provider (PSP). Each provider has 64 of them per money
config, one per shard (ref `<provider>:<shard>`, the provider's name and the shard): a payment books
to the shard of its transaction uuid, so a deposit, its chargeback or refund and a withdrawal's
payout of one transaction use the same account.
Deposits come from it (it goes negative: the provider owes us what it collected), withdrawals go to
it. The provider's balance, the one to match against its settlement reports, is the sum of its
shards; a shard alone may be positive even when the sum isn't. An account booked before the
sharding (ref the bare provider name) keeps its balance and counts in the sum; a chargeback or
refund of a payment booked there goes to its transaction's shard.

#### 71 `casino_aggregator_clearing`

Money in transit with a casino aggregator: stakes in, wins out. Positive: the players lost more
than they won there — the casino's net result. Each aggregator has 64 of them per money config, one
per shard (ref `<aggregator_id>:<shard>`): a round books to the shard of its round id, so its bet,
win and rollback use the same account. The aggregator's balance, the one to match against its
reports, is the sum of its shards; a shard alone may be negative even when the sum isn't. An account
booked before the sharding (ref the bare aggregator id) keeps its balance and counts in the sum; a
rollback of a round booked there goes to the round's shard.

#### 72 `tax_payable`

Tax withheld from players' withdrawals, owed to a tax authority, per country, sharded by player
(ref `<country>:<shard>`, 64): what is owed to a country is the sum of its shards. Never negative.
Booked by `WithdrawalPaid` with `tax` and `tax_country`.

#### 73 `house_fx_position`

The house's open currency exposure from conversions, per currency, sharded by player (64; the
exposure is the sum): a conversion of €10 into $10.80 puts +1000 on the euro position and −1080 on
the dollar one, both on the player's shard.

#### 74 `house_manual_adjustment`

The counterpart of staff corrections (`BalanceAdjusted`): every manual credit comes from it, every
manual debit goes to it, with the actor and comment on the entry. Sharded by player (64).

#### 75 `house_opening_balance`

The counterpart of balances that come from outside the ledger's history: starting grants,
presaved balances, the cut-over from the old system. Sharded by the opened account's owner (64).

## Account status

| # | Status | Means |
| --- | --- | --- |
| 1 | `Open` | takes postings |
| 2 | `Closed` | ended at balance 0; never moves again ([closing accounts](1-how-the-ledger-works.md#closing-accounts)) |

## Posting results

The result of one operation (`PostingResult`): `1 Posted`, `2 AlreadyPosted`, `3 NothingToPost`,
and the refusals `4 InsufficientFunds`, `5 AccountClosed`, `6 PreconditionFailed`,
`7 IdempotencyConflict`, `8 Invalid`, `9 Unavailable`. `10 RetryTransaction` is internal: it never
reaches a caller of the API. What each means and writes:
[Results and refusals](1-how-the-ledger-works.md#results-and-refusals).

## Reasons

Why a balance changed (`UpdateBalanceReason`): the platform's own list, same numbers and names, so
any platform reason can be posted and read back; 97–106 are new reasons the ledger proposed for
money the platform didn't record before. Every entry carries one. Some operations fix their reason,
others take it from the caller.

**Open:** the chart doesn't restrict which reasons an operation accepts yet; an operation that takes
the caller's reason accepts any of them. The table below is the intended mapping.

| # | Reason | When | Operation |
| --- | --- | --- | --- |
| 1 | `Initial` | a new account's starting balance (play money and bots get a grant) | `BalanceOpened` |
| 2 | `ManualBalanceEdit` | a staff correction | `BalanceAdjusted` |
| 3 | `LogicErrorRestore` | money returned after a game-server logic error | `PokerCashedOut` |
| 4 | `MaintenanceRestore` | money a crashed or stopped game left behind | `PokerRestored` |
| 5 | `DepositApproveByPp` | the provider approved a deposit | `DepositApproved` |
| 8 | `WithdrawalDeclineByPrm` | PRM declined a withdrawal | `WithdrawalWithheld` |
| 9 | `WithdrawalCancelByPlayer` | the player cancelled a withdrawal | `WithdrawalReturned` |
| 10 | `WaitlistReserve` | the player joined a waitlist | `PokerWaitlistReserved` |
| 11 | `WaitlistReturn` | the player left a waitlist (by hand, logout or restore) | `PokerWaitlistReturned` |
| 12 | `BuyIn` | seated from a waitlist; a tournament registration | `PokerBoughtIn`, `TournamentBoughtIn` |
| 13 | `Rebuy` | more chips, at a cash table or in a tournament | `PokerBoughtIn`, `TournamentBoughtIn` |
| 14 | `AutoRebuy` | an automatic rebuy | `PokerBoughtIn`, `TournamentBoughtIn` |
| 15 | `Cashout` | chips off a table | `PokerCashedOut` |
| 16 | `WinLoss` | a poker hand's result | `PokerHandNetsSettled` |
| 17 | `WinLossFinalization` | the last hand of a player leaving the table | `PokerHandNetsSettled` (as left_table) |
| 18 | `Rakeback` | rake returned to the player | `PokerRakebackPaid` |
| 19 | `ReferralBonus` | a bonus for referring players | `PromoCredited` |
| 20 | `TournamentCashout` | the player left a tournament table; chips burned | `TournamentCashedOut` |
| 22 | `TournamentLogicErrorRestore` | a tournament refunded after a logic error | `TournamentRefunded` |
| 23 | `TournamentMaintenanceRestore` | a tournament refunded after maintenance | `TournamentRefunded` |
| 24 | `ShowdownWinLoss` | a Showdown hand's result | `PokerHandNetsSettled` |
| 25 | `ShowdownWinLossFinalization` | the last Showdown hand of a player leaving | `PokerHandNetsSettled` (as left_table) |
| 26 | `AdMobReward` | a reward for watching an ad | `PromoCredited` |
| 27 | `WithdrawalWebhookDeclineByPp` | the provider declined a withdrawal | `WithdrawalReturned` |
| 28 | `AwardTournamentPrizes` | a tournament prize | `TournamentPrizeAwarded` |
| 29 | `DepositBonus` | a deposit bonus, credited to the table | `PromoCredited` |
| 31 | `WithdrawalRequestDeclineByPp` | the provider refused the request | `WithdrawalReturned` |
| 32 | `WithdrawalCurrencyToPpCurrencyConversionFail` | conversion to the provider's currency failed | `WithdrawalReturned` |
| 41 | `WithdrawalRequestByPlayer` | the player asked to withdraw | `WithdrawalRequested` |
| 43 | `WithdrawalApproveByPrmFail` | PRM approval failed; money back | `WithdrawalReturned` |
| 44 | `WithdrawalApproveByPp` | the provider paid out | `WithdrawalPaid` |
| 45 | `WithdrawalCurrencyFromPpCurrencyConversionFail` | conversion back from the provider's currency failed | `WithdrawalReturned` |
| 48 | `TransferMoneyP2P` | one player sends money to another | `P2pTransferred` |
| 49 | `SignInBonus` | a sign-in bonus on promo days | `PromoCredited` |
| 50 | `SignUpBonus` | a bonus for new players | `PromoCredited` |
| 51 | `DailyBonus` | the daily play-money bonus | `PromoCredited` |
| 52 | `ReceiveMoneyP2P` | the receiving side of a transfer | `P2pTransferred` (the same entry as 48) |
| 55 | `WithdrawalCancelByPrm` | PRM cancelled a withdrawal | `WithdrawalReturned` |
| 56 | `CastaCentTicket` | a CastaCent ticket prize | `PromoCredited` |
| 57 | `ContestPrize` | a contest prize | `PromoCredited` |
| 58 | `CastaCentAdditionalPrize` | an extra CastaCent prize | `PromoCredited` |
| 59 | `CastaDollarAdditionalPrize` | an extra CastaDollar prize | `PromoCredited` |
| 60 | `VolunteerSalary` | pay for volunteer work | `PayrollPaid` (the platform spells it VolounteerSalary) |
| 61 | `MoralDamageRefund` | compensation for a problem the house caused | `CompensationPaid` |
| 62 | `BugBountyPrize` | a bug bounty | `PromoCredited` |
| 63 | `DobPrize` | the birthday prize | `PromoCredited` |
| 65 | `InstantFixedDepositBonus` | a fixed bonus paid on deposit | `PromoCredited` |
| 66 | `FireKeeperBonus` | the FireKeeper bonus | `PromoCredited` |
| 67 | `KickStarterBonus` | the KickStarter bonus, credited to the table | `PromoCredited` |
| 69 | `CastaClanBonus` | the clan bonus | `PromoCredited` |
| 70 | `VolunteerStartSession` | volunteer pay at session start | `PayrollPaid` |
| 71 | `VolunteerEndSession` | volunteer pay at session end | `PayrollPaid` |
| 72 | `EmployeeStartPrize` | employee prize at session start | `PayrollPaid` |
| 73 | `EmployeeEndPrize` | employee prize at session end | `PayrollPaid` |
| 74 | `CasinoBet` | a casino stake | `CasinoBetPlaced` |
| 75 | `CasinoWin` | a casino win | `CasinoWinPaid` |
| 76 | `CasinoRefund` | the aggregator refunds a stake | `CasinoWinPaid`, `CasinoRolledBack` |
| 77 | `CasinoRollback` | the aggregator undoes a round | `CasinoRolledBack` |
| 78 | `ManagedPlayerTopUp` | money for a house-managed player | `ManagedToppedUp` |
| 79 | `ManagedPlayerFlushBalance` | a house-managed player's money taken back | `ManagedFlushed` |
| 80 | `DepositRefundedByPrmPersonMismatch` | PRM refused a held deposit: the payer is someone else | `DepositRefunded` |
| 81 | `DepositRefundedByPrmNonVerifiedCard` | PRM refused a held deposit: card not verified | `DepositRefunded` |
| 82 | `DepositRefundedByPrmNonVerifiedAccount` | PRM refused a held deposit: account not verified | `DepositRefunded` |
| 83 | `PresavedBalance` | a balance saved before the account existed | `BalanceOpened` |
| 91 | `WithdrawalRejectByRiskManager` | risk rejected a withdrawal | `WithdrawalWithheld` |
| 92 | `WithdrawalCancelByRiskManager` | risk cancelled a withdrawal | `WithdrawalReturned` |
| 93 | `CasinoBonusCompleted` | a casino bonus met its wagering | `CasinoBonusSettled` |
| 94 | `CasinoWageringBet` | a stake that counts toward wagering | `CasinoBetPlaced` |
| 95 | `PromoCodeBonus` | a promo-code bonus | `PromoCredited` |
| 96 | `CasinoBonusForfeiture` | a casino bonus cancelled or forfeited | `CasinoBonusSettled` (a forfeiture inside a withdrawal request is booked under the request's 41) |
| 97 | `CasinoDepositReserved` | a deposit set aside for a casino bonus | `CasinoDepositReserved` |
| 98 | `CasinoDepositReleased` | that reservation released | `CasinoDepositReleased` |
| 99 | `CasinoBonusActivated` | a casino bonus activated | `CasinoBonusActivated` |
| 100 | `TournamentClosed` | a closed tournament's rest to the house | `TournamentClosed` |
| 101 | `CurrencyConverted` | a currency conversion | `CurrencyConverted` |
| 102 | `DepositHeld` | a deposit received but held for PRM review | `DepositHeld` |
| 103 | `DepositReleased` | PRM cleared a held deposit | `DepositReleased` |
| 104 | `FundsConfiscated` | money taken from a player for good | `FundsConfiscated` |
| 105 | `DepositChargedBack` | the payer reversed a deposit | `DepositChargedBack` |
| 106 | `DebtWrittenOff` | the house forgave a player's debt | `DebtWrittenOff` |

**State only — never posted** (the platform's payment state log; no money moves):
7 `WithdrawalApproveByPrm`, 30 `WithdrawalRequestApproveByPp`, 33 `DepositRequestByPlayer`, 34 `DepositLinkGenerationByPp`, 35 `DepositLinkGenerationByPpFail`, 36 `DepositPreparation`, 37 `DepositPreparationFail`, 38 `DepositQueueByPp`, 39 `DepositDeclineByPp`, 40 `DepositCurrencyConversionFail`, 42 `WithdrawalRequestedByPlayerFail`, 46 `DepositRequestByPlayerFail`, 47 `WithdrawalWebhookQueueByPp`, 54 `ExpireDepositLink`, 84 `DepositWebhookAuthPending`, 85 `DepositWebhookAuthorized`, 86 `DepositWebhookRefundPending`, 87 `DepositWebhookRefunded`, 88 `DepositWebhookRefundedPartially`, 89 `DepositWebhookRefundFailed`, 90 `WithdrawalApproveByRiskManager`.

**Never posted:** 6 `PendingWithdrawal` (unused; never posted); 21 `CalculateTournamentPrize` (prize calculation; moves no money, never posted); 53 `ReceiveSignUpBonusDeprecated` (deprecated; never posted); 64 `ManualBalanceEditDeprecated` (deprecated; never posted); 68 `ShowdownBonuses` (a label for the Showdown bonuses, whose money goes as 67; never posted).

## Smaller enums

**Payment providers** (`PspId`, the platform's numbers; the provider's name is the ref of
its clearing account): 1 Skrill, 2 MuchBetter, 3 Neteller, 4 Paysoft, 5 InterKassa, 6 Test,
7 Internal, 8 GumBallPay, 9 P2Pay, 10 Kvitum, 11 MonoFop, 12 InternalCrypto, 13 FourBillPix,
14 UnityFinance, 15 InsideEx, 16 Payplay, 17 FourBillMercadoPago, 18 PayplaceIban,
19 PayplaceCard, 20 PayplaceAppleGooglePay.

| Enum | Values | Used by |
| --- | --- | --- |
| `ConfiscatedFrom` | 1 Available, 2 PendingWithdrawal, 3 Withheld | [`FundsConfiscated`](3-operations/payments.md#fundsconfiscated--post-fundsconfiscate) |
| `HangingMoney` | 1 Table, 2 WaitlistEntry | [`PokerRestored`](3-operations/poker.md#pokerrestored--post-pokerrestore) |
| `CasinoBonusState` | 1 NotActive, 2 Active, 3 Completed, 4 Cancelled | the casino bonus ([states](3-operations/casino-bonus.md#the-bonus-states)) |
| `StorageErrorType` | 1 Unavailable, 2 Retryable, 3 Duplicate, 4 ConcurrencyViolation, 5 Corrupt, 6 Rejected | boxpp's (`service/spec/enums/StorageErrorType.yaml`), internal: why the database failed a call (logged; the caller sees `Unavailable`) |
