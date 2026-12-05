# ledger_service

A double-entry ledger as a boxpp service: HTTP `public` (reads) and `admin` (postings), RabbitMQ
`payments` (payment events in, `EntryPosted` out), `chron/reconcile`, PostgreSQL `ledger`. The spec
is `protocol/spec/service/LedgerService.yaml`; handlers are `src/<EndpointHeaderName>.cpp`;
`src/Ledger.cpp` wires the engine. The engine is the library in `ledger/` (its own README).
`README.md` is the tour, `HANDOVER.md` the decisions and open questions, `COMPATIBILITY.md` the
map from every platform balance operation (`UpdateBalanceReason`) to its endpoint — keep it in
step when an endpoint or template changes.

## Building

The demo's rules apply (`examples/demo_service/CLAUDE.md`, "Building"): Docker only, from the
repository root, the log live in a visible terminal tab, never piped or redirected, colour kept,
tests always built and run in the `tester` stage.

```sh
docker build -f examples/ledger_service/docker/Dockerfile.builder -t ledger-service --progress=plain .
```

It builds standalone (`cmake -S examples/ledger_service`), not inside boxpp's main build:
`boxpp_generate_protocol()`'s target names are global, so two protocols can't share a tree.

## Local environment

```sh
tools/boxpp-terraform -chdir=examples/ledger_service/infra/local init     # once
tools/boxpp-terraform -chdir=examples/ledger_service/infra/local apply -auto-approve
examples/ledger_service/scripts/story.sh                                    # the live walk-through
```

| Port | What |
| --- | --- |
| 9180 | HTTP `public`: `/health`, `/players/{player}/balances`, `/entries/{entry}` (`X-API-Key`) |
| 9181 | HTTP `admin`: deposits, withdrawals, transfers, adjustments, reversals (`X-API-Key`) |

Containers: `ledger-service-service`, `ledger-service-postgres-ledger`,
`ledger-service-rabbitmq-payments` (publish with `rabbitmqadmin` inside it, as `story.sh` does).

## Rules

- **Everything on the wire is a number or an enum** (`protocol/spec/enums`): currencies are ISO 4217
  numeric codes, reasons and providers the platform's enums, account types and templates the chart's
  (`AccountType.yaml`, `JournalTemplate.yaml` are generated: `ledger_protocol_enums`). Strings only
  for ids and free text.
- **Money is integer minor units.** Never a float, never a negative transfer amount (the direction
  is from → to).
- **Postings go through templates** (`ledger/src/templates/`), never ad-hoc `JournalEntrySpec`s in a
  handler, and never SQL against the journal tables: they are append-only, and the reconciler
  reports anything that writes around the engine.
- **Every posting has an idempotency key**, from the caller or the template (payments: transaction
  + state).
- **A schema change is a new migration**, then `tools/boxpp db snapshot examples/ledger_service`;
  commit `schema.sql` with it. The storage's table classes come from that snapshot.
- **The seed migration is generated** from the chart (`ledger_seed_sql`); `core_test` fails when
  they differ.
- Handlers answer through `ledger_service::answer()` / `published()`, so every outcome maps to the
  same status codes.
