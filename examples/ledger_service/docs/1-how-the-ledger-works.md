# How the ledger works

[← The ledger](README.md) · [The catalogue →](2-catalogue.md)

- [In one paragraph](#in-one-paragraph)
- [Accounts](#accounts)
- [Signs: what a balance means](#signs-what-a-balance-means)
- [Journal entries, transfers and postings](#journal-entries-transfers-and-postings)
- [Anatomy of one operation](#anatomy-of-one-operation)
- [Operations and their allowed flows](#operations-and-their-allowed-flows)
- [Decided on the locked balances (planners)](#decided-on-the-locked-balances-planners)
- [How one posting runs](#how-one-posting-runs)
- [Idempotency: the same request twice is one entry](#idempotency-the-same-request-twice-is-one-entry)
- [Results and refusals](#results-and-refusals)
- [Closing accounts](#closing-accounts)
- [Corrections: nothing is edited](#corrections-nothing-is-edited)
- [Reconciliation: the invariants](#reconciliation-the-invariants)
- [The tables](#the-tables)

## In one paragraph

The ledger is the book of record of every money movement on the platform: what each player has
(spendable, on a table, waiting to be paid out, owed), what the house earned and spent, and what is
in transit with payment providers and casino aggregators. Money never appears or disappears: every
movement takes it **from** one account **to** another. One business event — a deposit, a poker
hand, a casino bet — is one **journal entry** of one or more such transfers, written all together or
not at all. Balances are never set; they are the sum of everything that moved, and the history that
produced them is kept forever. A mistake is corrected by a new entry, never by editing an old one.

## Accounts

An account is one pot of money, and five things name it:

| Part | What it says | Example |
| --- | --- | --- |
| **type** | what the pot is, from the [chart of accounts](2-catalogue.md#account-types) | `player_available`, `house_rake`, `psp_clearing` |
| **owner** | whose it is: the player's id, or 0 for the house, a counterparty or a tournament | `101` (Alice), `0` |
| **money type** | what kind of money | real money, play money, tournament chips, rake points |
| **currency** | in which currency | EUR (978), USD (840), TournamentChip (2001) |
| **ref** | which one, for types that keep one pot per something | the table `table-7`, the provider `Skrill`, the bonus `bonus-e1`; empty for most player types |

So Alice's spendable euros and her spendable dollars are two accounts; her chips on table 7 and on
table 9 are two more. The type decides whether an owner and a ref are required
([owner types](2-catalogue.md#owner-types), [account ref types](2-catalogue.md#account-ref-types)); an account
built any other way is refused.

**Accounts are created on first use.** No one opens an account in advance: the first operation that
names one creates it, with balance 0. An operation that only *reads* an account (a deposit reads the
player's debt to repay it first) creates it too, so a `player_debt` row with 0 appears on a player's
first deposit. A refused operation creates nothing.

Each account row carries its **balance**, its **seq** (how many postings it has had: 1, 2, 3, … with
no gaps) and its **status** (Open or Closed).

## Signs: what a balance means

A balance is everything that came in minus everything that went out. Money enters the ledger only
from an account that may go negative — a source outside the players: a payment provider, the
house's expense budgets, the opening balances, a tournament's chip issuer. So **the balances of all
accounts in one money type and currency always add up to exactly 0**: what the players hold is
matched, to the cent, by where it came from.

| Balance | Reads as |
| --- | --- |
| player account `+` | the player has it (available, on a table, waiting to be paid out, held) |
| `player_debt` `−` | the player owes it |
| `psp_clearing` `−` | the provider collected it from payers and still has to settle it to us; `+` we paid out more than it collected |
| `casino_aggregator_clearing` `+` | players staked more than they won with the aggregator (the casino's gross gaming result); `−` the opposite |
| house income `+` (`house_rake`, `house_fee_income`, `house_confiscation`, `house_bonus_forfeit`) | the house earned it |
| house expense `−` (`house_bonus_expense`, `house_payroll_expense`, …) | the house spent it |
| `house_opening_balance` `−` | balances brought in from outside the ledger's history |
| `tournament_pool` `+` | the prize pool owed to the participants |
| `tournament_chip_issuer` `−` | the chips in play |

Whether an account may go below zero is a property of its type (`allow_negative` in the
[chart](2-catalogue.md#account-types)). A player's money account never may: an operation that
would take it below zero is refused with `InsufficientFunds`, and the check holds at every step
inside the entry, not only at the end.

## Journal entries, transfers and postings

| Thing | Is | Table |
| --- | --- | --- |
| **journal entry** | one business event: which operation, why (reason), who (actor, comment), its idempotency key, the service that posted it | `ledger_journal_entry` |
| **link** | a pointer from the entry to something outside the ledger: the payment transaction, the table, the poker hand, the casino round, the bonus, another entry | `ledger_journal_entry_link` |
| **transfer** | one movement inside the entry: from an account, to an account, a positive amount. Both accounts are in the same money type and currency | `ledger_transfer` |
| **posting** | one side of a transfer on one account: `−amount` on the from account, `+amount` on the to account, with the account's new seq and balance | `ledger_posting` |

A transfer always has exactly two postings, so every entry sums to zero. Because each posting keeps
the account's `seq` and `balance_after`, any balance at any moment can be read back and proven: the
postings of an account, in seq order, are its full statement.

## Anatomy of one operation

Alice (player 101) deposits €100 through Skrill. The provider's clearing account pays her available
balance; her debt account is read (a deposit repays debt first) and so created with 0.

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

What to notice:

- **One entry, one transfer, two postings.** Posting 1 takes 10000 from Skrill's clearing account
  (−10000), posting 2 gives it to Alice (+10000). Their sum is 0.
- **Three accounts appeared**: Alice's available (seq 1), her debt (seq 0: read, never moved) and
  Skrill's clearing account in euros.
- **The idempotency key** is the payment's transaction plus its state (`…:deposit_approved`): the
  same webhook again is the same entry.
- **The link** ties the entry to the payment transaction, so the payment's history can be found
  from the payment's id.
- **Skrill's clearing account is now −10000**: Skrill holds €100 that it owes us until it settles.
  The sum of the two balances is 0.

## Operations and their allowed flows

Every entry is posted by an **operation** (`LedgerOperation`):
`DepositApproved`, `PokerHandNetsSettled`, `CasinoBetPlaced`, 41 in all. An operation is named
after the event, area first and in the past tense, and the same words name its request, its
endpoint and its code:

| Event | Request | Endpoint | Ledger function |
| --- | --- | --- | --- |
| `CasinoBonusActivated` | `CasinoBonusActivated` | `POST /casino/bonus/activate` | `casino::bonusActivated` |

An operation's **rules** say which accounts it moves and how much (that is its page in
[Operations](3-operations/README.md)). On top of that, the chart lists, for every operation, the
**flows it may post**: the pairs *from account type → to account type*. `DepositApproved` may move
`psp_clearing → player_debt`, `psp_clearing → player_available` and
`house_psp_fee_expense → psp_clearing`, and nothing else. A transfer outside its list is refused
(`Invalid`) even if the code asked for it: a second, independent safety net against a bug in a rule.

Every entry also carries:

- an **operation version** (all are 1 today): when a rule changes in a way that matters for history, it
  becomes version 2, and old entries keep saying which version made them;
- a **reason** (`UpdateBalanceReason`, the platform's 106 reasons): fixed by the operation (a deposit
  is always `DepositApproveByPp`) or chosen by the caller among the reasons the operation documents
  (a cash-out is `Cashout` or `LogicErrorRestore`). The catalogue doesn't restrict the reasons yet:
  any reason is accepted today ([open](2-catalogue.md#reasons));
- the **service** that posted it (`ledger_service`).

## Decided on the locked balances (planners)

Most operations know their transfers from the request alone: a P2P transfer of €70 moves €70.
Some can only decide once they see the balances, and must see them **locked**, so that nothing
changes between looking and moving:

| Operation | Decides on the locked balances |
| --- | --- |
| deposit approved / released | how much of the deposit repays the player's debt, how much becomes available |
| deposit charged back | how much comes from available, how much becomes debt |
| debt written off | the whole debt, whatever it is now |
| waitlist returned, poker cash-out (all), restore, managed flush | the whole balance of the account being emptied |
| seating from a waitlist, tournament buy-in from a waitlist | what the entry pays, what goes back, what available adds |
| casino bet / win / rollback, bonus settlement | where a stake comes from and where a win goes, by the bonus's state |
| tournament prize, close | the overlay the house adds; the pool's rest |

That part of a rule is its **planner**: it runs inside the transaction, after the locks, and adds
transfers (or refuses with `PreconditionFailed`). Its inputs are part of the request's fingerprint
(see [idempotency](#idempotency-the-same-request-twice-is-one-entry)).

When a planner finds nothing to move — a lost casino round, an empty flush — the answer is
`NothingToPost` and no entry is written (accounts the operation closes are still closed if they are
empty: [an empty tournament closes](3-operations/tournaments.md#tournamentclosed--post-tournamentclose)).

## How one posting runs

One operation is one database transaction:

1. **The request is checked against its model** (types, limits, required fields). A bad request is
   HTTP 400 for the whole batch, before anything runs.
2. **The operation's rule builds the entry**: accounts, fixed transfers, links, the key. A request
   the rule refuses (two amounts in different currencies, a tax without a country) is `Invalid`.
3. **The entry is checked against the chart**: the operation is enabled, every account has the right
   shape, every fixed transfer is an allowed flow, an operation that needs an actor has one.
4. **Every account the entry names is resolved** (created if new) and **locked**, in account-id
   order, so two operations on the same accounts wait for each other instead of deadlocking.
5. **Idempotency** is checked under the locks: the key seen before answers `AlreadyPosted` (same
   request) or `IdempotencyConflict` (another request).
6. **Entries this one acts on** are checked (a rollback's targets must not be reversed or rolled back
   already; an entry rolled back can't be reversed).
7. **The planner runs** on the locked balances and adds its transfers.
8. **Postings are computed**, transfer by transfer: each account's next seq and balance. A player
   account below zero at any posting → `InsufficientFunds`; a closed account → `AccountClosed`; an
   account to close that wouldn't end at 0 → `PreconditionFailed`.
9. **The entry is written**: the entry, its links, its transfers, their postings; each account's
   balance is updated **only if its seq is still the one locked** (a guard against anything writing
   around the ledger); accounts to close are closed.
10. **Commit.** A transaction the database kills — a deadlock, a serialization failure or a lock
    timeout — is rolled back and the whole posting runs again in a new one, 10 attempts in all;
    when the last one dies too, the answer is `Unavailable`. Any other database failure (the
    database is down, a statement fails) is `Unavailable` at once, without a retry. Either way the
    transaction was rolled back and nothing was written — retrying the item later is safe.

## Idempotency: the same request twice is one entry

Every operation carries an **idempotency key**: the caller's (`idempotency_key` in the request) or
one the operation derives from the request's own ids:

| Operations | Key |
| --- | --- |
| payments (deposit, withdrawal) | `<transaction_id>:<state>`: `…:deposit_approved`, `…:withdrawal_paid`, … |
| deposit charged back | `<transaction_id>:chargeback:<provider_status>` |
| casino bet, win, rollback | `casino:<aggregator_tx_id>` |
| casino deposit reservation / release | `casino-deposit:<deposit_id>:reserve` / `…:release` |
| casino bonus activation / settlement | `wallet:<bonus_id>:activate` / `wallet:<bonus_id>:settle:<settlement_id>` |
| tournament prize / close | `tournament:<tournament_id>:prize:<prize_id>` / `tournament:<tournament_id>:close` |
| poker restore | `restore:<restore_run_id>:<the account's digest>` |
| reversal | `reverse:<journal_entry_id>` |
| everything else | the caller's `idempotency_key` |

The ledger also stores a **fingerprint of the request** (`request_hash`: the operation, version,
reason, service, links, transfers, accounts read, entries acted on, accounts closed and the
planner's inputs — not the actor, comment or metadata). Then:

| The key was… | Answer | Written |
| --- | --- | --- |
| never seen | `Posted`, the new entry | the entry |
| seen with the same fingerprint | `AlreadyPosted`, the **first** entry's id | nothing |
| seen with another fingerprint | `IdempotencyConflict` (the first entry's id, and why) | nothing |

So a webhook delivered twice, a RabbitMQ event redelivered, or the same deposit arriving both ways is
one entry. Two requests racing with the same key are one entry too: the second waits for the first's
lock and then answers `AlreadyPosted`.

## Results and refusals

Every item gets a **receipt** with a `PostingResult`:

| # | Result | Means | Written |
| --- | --- | --- | --- |
| 1 | `Posted` | a new entry; the receipt lists every moved account's balance after it | the entry |
| 2 | `AlreadyPosted` | the same request was posted before; its entry's id | nothing |
| 3 | `NothingToPost` | accepted, but nothing moves (a lost round, an empty flush) | no entry; empty accounts it closes are closed |
| 4 | `InsufficientFunds` | an account that may not go negative would | nothing |
| 5 | `AccountClosed` | an account the entry moves is closed | nothing |
| 6 | `PreconditionFailed` | the rule refused on the locked balances (nothing held, bonus not live, …) | nothing |
| 7 | `IdempotencyConflict` | the key was used for a different request | nothing |
| 8 | `Invalid` | the request breaks the chart or the rule (wrong shape, disallowed flow, a reversal of a reversal) | nothing |
| 9 | `Unavailable` | the database failed or stayed busy; retrying is safe | nothing |

"Nothing" is literal: a refused operation leaves no entry, no posting and not even the accounts it
would have created. Every refusal comes with its reason in words (`error`). Examples of each are in
[Corrections and refusals](3-operations/corrections-and-refusals.md).

## Closing accounts

Accounts that live for one thing are **closed** when that thing ends: a waitlist entry when the
player is seated or leaves, a table account when the player leaves the table, a held deposit when it
is released or refunded, a tournament's pool and chip issuer when it closes, a casino bonus's
accounts when it settles. Rules:

- only an account at **balance 0** closes (otherwise `PreconditionFailed`);
- a closed account never moves again: an operation that would move it is refused with
  `AccountClosed` ([example](3-operations/corrections-and-refusals.md#accountclosed));
- a closed account stays in the database and in the player's balances (status `2 Closed`) with its
  full history.

Accounts that live as long as the player (available, debt, pending withdrawal) are never closed.

## Corrections: nothing is edited

The four journal tables are **append-only**: the database itself refuses an `UPDATE` or `DELETE` on
them. A wrong entry is corrected by a **reversal**: a new entry that moves every transfer of the
original back, under the same operation, with the reason, actor and comment of the correction.

- an entry is reversed **at most once** (the second request answers `AlreadyPosted` with the
  reversal);
- a reversal is **never reversed** (`Invalid`): post the right operation again instead;
- an entry a casino rollback acted on can't be reversed, and an entry that was reversed can't be
  rolled back: the money would come back twice;
- a reversal needs the money to be there: reversing a deposit the player already spent is
  `InsufficientFunds`;
- a reversal moves only open accounts: reversing an entry whose account has closed since (a
  cash-out that closed the table) is `AccountClosed`;
- a reversal copies the original's links, and its reason, actor and comment are the correction's.

[Reversal example](3-operations/corrections-and-refusals.md#entryreversed--post-entryreverse).

## Reconciliation: the invariants

A scheduled job (`chron/reconcile`, every minute and at start) re-checks the ledger from the
database alone, incrementally (each account from its last verified point). A violation means
something wrote around the ledger; it is logged as an error and never "fixed" automatically.

| # | Invariant |
| --- | --- |
| I1 | every entry sums to 0 per money type and currency |
| I1b | every transfer has exactly its two postings, `−amount` on from and `+amount` on to |
| I2 | an account's balance is the sum of its postings, and each posting's `balance_after` continues the previous one |
| I3 | an account's postings are numbered 1, 2, 3, … without gaps, and its `seq` is the last one |
| I4 | no account that may not go negative ever went negative, at any posting |
| I5 | no transfer crosses money types or currencies |
| I6 | the journal tables are append-only (a database trigger) |
| I7 | a closed account holds 0 |
| I9 | all balances of one money type and currency sum to 0 |
| I10 | every account has its type's shape (owner, ref) |
| I11 | rake points issued are exactly the rake × 1,000,000 ([rake points](3-operations/poker.md#rake-points)) |

(I8 is not used.)

## The tables

The database `ledger` (PostgreSQL), from `db/ledger/migrations`:

| Table | One row is | Written by | Changes? |
| --- | --- | --- | --- |
| `ledger_account` | an account: `type_id`, `owner_id`, `money_type_id`, `currency_id`, `ref` (unique together), `balance`, `seq`, `status_id`, `created_at`, `closed_at` | every posting (balance, seq), a close | balance, seq, status only |
| `ledger_journal_entry` | an entry: `operation_id`, `operation_version`, `reason_id`, `service`, `idempotency_key` (unique), `request_hash`, `metadata`, `reverses_journal_entry_id` (unique), `actor`, `comment`, `created_at` | every posting | never |
| `ledger_journal_entry_link` | a link: `journal_entry_id`, `type_id`, `ref` | every posting with links | never |
| `ledger_transfer` | a transfer: `journal_entry_id`, `from_account_id`, `to_account_id`, `amount` (> 0), `group_ref`, `created_at` | every posting | never |
| `ledger_posting` | a posting: `journal_entry_id`, `transfer_id`, `account_id`, `seq` (unique per account), `amount` (≠ 0), `balance_after`, `created_at` | every posting | never |
| `ledger_reconciliation_checkpoint` | the last verified `seq` and balance of an account | the reconciliation job | yes |
| `ledger_account_type`, `ledger_owner_type`, `ledger_account_ref_type`, `ledger_link_type`, `ledger_operation`, `ledger_reason`, `ledger_money_type`, `ledger_currency`, `ledger_account_status` | the catalogue: one row per value of its enum, with its code | the migrations only | only by a migration |

Every `…_id` column that names a catalogue value is a foreign key to its catalogue table, so the
database refuses a value the catalogue doesn't have. The service refuses to start if the catalogue
tables differ from the chart it was built with.
