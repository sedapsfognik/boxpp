# The ledger — specification

This is the ledger described for people: what it keeps, what every operation does to the money,
and the exact rows each one writes. It is the **specification**: a change to how the ledger behaves
starts here, in words, and the code, the YAML spec and the tests follow it
([Changing the ledger](5-changing-the-ledger.md)).

Every example in these pages was produced by the ledger itself: `examples/render.py` runs one story
against the real service on an empty database and writes each operation's request, answer and rows
into the pages. Nothing in a "Rows written" block is typed by hand.

## Where to read

| I want to… | Read |
| --- | --- |
| Understand the ledger in ten minutes | [How the ledger works](1-how-the-ledger-works.md) |
| Know what an account, a money type, a ref or a link is | [The catalogue](2-catalogue.md) |
| See what one operation does, with its rows | [Operations](3-operations/README.md) — one page per area |
| Call the ledger (HTTP, RabbitMQ), read balances | [The API](4-api.md) |
| Change a rule, add an account type or an operation | [Changing the ledger](5-changing-the-ledger.md) |
| Regenerate the examples | [examples/README.md](examples/README.md) |

### Operations by area

| Area | Operations |
| --- | --- |
| [Payments](3-operations/payments.md) | deposits (approved, held, released, refunded, charged back), withdrawals (requested, paid, returned, withheld), confiscation, debt write-off |
| [Poker](3-operations/poker.md) | waitlist, buy-in, hand settlement, rake points, rakeback, cash-out, restore |
| [Tournaments](3-operations/tournaments.md) | buy-in, refund, chips, cash-out, prizes and overlay, close |
| [Casino](3-operations/casino.md) | bet, win, lost round, partial bet, rollback |
| [Casino bonus](3-operations/casino-bonus.md) | deposit reservation, activation, bets and wins on a bonus, held wins, settlement, cancel |
| [Promotions and operations](3-operations/promotions-and-operations.md) | promo credit, compensation, payroll, P2P, managed players, staff adjustment, opening balance, currency conversion |
| [Corrections and refusals](3-operations/corrections-and-refusals.md) | reversal, every refusal, batches |

## Conventions in these pages

- **Amounts are integers in minor units** (cents for euros): `10000` is €100.00. The ledger never
  stores a fraction or a floating-point number. Rake points are millionths of a cent.
- **Account names** are the one thing composed for reading: a `ledger_account` row's id, its type's
  code, its owner and its ref, as `#id type · owner · ref`. `#18 player_in_play · p101 · table-7` is
  account 18: type `player_in_play`, `owner_id` 101 (Alice), `ref` `table-7`. House and counterparty
  accounts have no owner (`psp_clearing · Skrill:12`); a sharded house account's ref is its shard
  (`house_rake · shard 5` has `ref` `5`). Prose names accounts without their id.
- **Money** in a table is the account's money type and currency: `EUR` is real money in euros;
  `chips`, `play money`, `allowance EUR`, `slot EUR`, `points EUR` are the others
  ([money types](2-catalogue.md#money-types)).
- **Values are the database's own.** A request's ids (a payment's transaction uuid
  `00000000-0000-4000-8000-0000000000NN`, a table `table-7`) appear in the tables exactly as sent;
  only an account's name is composed from its columns (below).
- **Codes** are written `number name`: operation `1 DepositApproved`, reason `5 DepositApproveByPp`.
  The number is what the database and the wire carry; the name is the spec's.
- **Balances change as `before → after`**; `new → 10000` is an account the operation created, `new, 0`
  one it created without moving money (it only read it), `Open → Closed` one it closed.

### The cast

| Player | Who | Appears in |
| --- | --- | --- |
| 101 | Alice | deposits, withdrawals, poker, tournaments, casino |
| 102 | Bob | held deposit, chargeback and debt, poker, payroll |
| 103 | Carol | refunded deposit, crash restore, tournament refund and overlay |
| 104 | Dave | a house-managed player |
| 105 | Eve | the casino bonus |
| 106 | Frank | a sign-up bonus, a partial bet, refusals |
| 107 | Grace | a casino rollback that leaves a debt, its write-off |
| 108 | Henry | a play-money starting grant |
| `anna.ops` | a staff member | confiscation, write-off, adjustments, reversal |

The story is one sequence ([examples/story.py](examples/story.py)): payments, poker, tournaments,
casino, the casino bonus, then the other operations. Ids grow along it, and a balance's "before" is
what the earlier steps left. A page sometimes shows a step from elsewhere in the story: the debt
write-off on the payments page writes off a debt a casino rollback created.

## The source of truth, file by file

| What | Machine-readable spec | Where these pages describe it |
| --- | --- | --- |
| Account types, money types, currencies, refs, links, results, reasons | `protocol/spec/enums/*.yaml` | [The catalogue](2-catalogue.md) |
| What each account type is (owner, ref, may it go negative) and which flows each operation may post | `src/logic/operations/chart/StandardCatalog.cpp` | [The catalogue](2-catalogue.md#account-types), each operation's "Allowed flows" |
| Requests, answers, amounts | `protocol/spec/models`, `protocol/spec/types` | each operation's "Request", [the API](4-api.md) |
| Endpoints, queues, the schedule | `protocol/spec/service/LedgerService.yaml` | [the API](4-api.md) |
| The posting rules (who pays whom, how much) | `src/service/<Operation>.cpp` (`LedgerService::plan<Operation>`) | each operation's "Rules" |
| Tables | `db/ledger/schema.sql` (from `db/ledger/migrations`) | [How the ledger works](1-how-the-ledger-works.md#the-tables) |
