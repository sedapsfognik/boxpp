# billing_service

account_service's deposits, withdrawals and payment-provider integrations as a boxpp service:
HTTP `public` (the player's, behind the gateway's API key), `admin` (staff and services) and
`callbacks` (the providers' webhooks), PostgreSQL `billing`, RabbitMQ `events`, a chron job for
Payplace's card holds. Balances are the ledger's (examples/ledger_service), always through its generated
client; what billing books there, and its events, are at-least-once calls (boxpp's outbox,
`../../docs/proposals/OUTBOX.md`).

| Read | For |
| --- | --- |
| `docs/DESIGN.md` | what owns what, the service graph, how specs are shared, how third-party APIs become clients |
| `docs/PORTING_GUIDE.md` | how code is ported and written here: rules, the foundation, where files go, contracts |
| `docs/HANDOVER.md` | every decision taken during the port, with the alternative not taken; open questions |
| `docs/source-notes/` | the old code, described piece by piece with file:line (the port's source) |

## Layout

- `protocol/spec/` — billing's spec; `clients/` holds the services billing calls as specs (each provider's
  API, account_service's, the exchange-rate API); the ledger's spec is imported at configure time
  (`cmake/BillingProtocol.cmake`).
- `src/service/BillingService.hpp` (+ one `<Operation>.cpp` per method) — the service class over the generated
  `BillingServiceBase`: the one entry point to the business logic and the owner of everything billing works
  with (the storage, the ledger, account_service, the exchange rates, the providers' integrations), built
  in its constructor from the `BillingSettings` `main.cpp` (`boxpp::runService<BillingService>`) read (`settings: BillingSettings`, derived from the
  generated `BillingServiceSettingsBase`: every resource, a `ClientSettings` per service billing calls,
  billing's own fields; the settings JSON is that model, flat). The base holds them (`settings()`) and the one HTTP transport every
  client shares (`clientTransport()`, which the providers' signing transports wrap). BillingService holds the
  generated clients of the ledger (admin and public), account_service and the exchange-rate API as `const`
  members built from those settings. One method per operation, answering
  a `boxpp::ServiceResult` whose failure kind is the status the endpoint answers (`boxpp::errorStatus`; the
  spec declares 400, 404, 409, 502 and 503 service-wide, boxpp's contract, ../../docs/proposals/ERROR_MACROS.md
  12). Calls to the ledger and account_service are their generated clients through `TRY` / `OR_<status>`
  (`getLedgerPublic()`, `getAccountService()`), no wrapper between. No globals.
- `src/triggers/Http*.cpp`, `Chron*.cpp` — one handler per endpoint: `BillingService& service` first, one call,
  `return Result::of(…)`. BillingService also holds boxpp's `Outbox` (built from `BillingSettings.outbox`,
  with the ledger's `LedgerServiceAdminSender` and billing's verdict on its 207s, `ledger/LedgerVerdicts`)
  and overrides `onRefused` (a refused withdrawal hold is closed: `withdrawals/RefusedHold`).
- `src/storage/` — the storage: `BillingStorage` + `BillingTx`.
- `src/psps/<provider>/` — the providers' integrations, and `psps/transport/` (their signing transports).
- `src/logic/` — pure code, no I/O: `core/`, `crypto/`, `money/` (amounts, fees, the available balance), and the pure parts
  of each area (`deposits/` limits, `cashier/` hints, `transactions/` report and comments, `withdrawals/`
  rules, transitions and rows, `accounts/` card mask order, `payments/` rows).
- `src/billing/` — what the service and the providers both use: `events/` (written in the caller's transaction),
  `payments/` (`Recorder`), `ledger/` (the postings billing owes and the verdict on the ledger's 207s), `money/Exchange`,
  `withdrawals/WithdrawalNotices` (Interkassa's poller writes them too). The operations' steps are private static members
  of `BillingService` (`src/service/<Step>.cpp` when several share one).
- `db/billing/` — dbmate migrations, `schema.sql` (`tools/boxpp db snapshot examples/billing_service`).

## Building

The ledger's rules apply (`examples/ledger_service/CLAUDE.md`): Docker only, from the repository root, the
log live in a visible terminal tab.

```sh
docker build -f examples/billing_service/docker/Dockerfile.builder -t billing-service --progress=plain .
```

`examples/billing_service/scripts/check-spec.sh` checks the spec without Docker (every generator on the
composed spec).

## Rules

- **A payment service provider is `psp` in every name** (types `Psp…`, functions and variables `psp…`,
  folders `psps/`, tables and columns `psp…`); "provider" only as an English word in prose. Kept: the wire
  enum values marked TODO(billing), Payplace's own resolution names, the ledger's `provider` field.
- **Billing decides, the ledger books.** No balance lives here. Every balance effect is a ledger posting
  made at least once: written in boxpp's `boxpp_outbox` in the same transaction as the status row that
  causes it (`payments::record` with a `ledger/LedgerRequests` effect: `tx.getLedgerAtLeastOnce(payment)`,
  ordered by the payment's uuid), delivered right after the commit and retried by boxpp until the ledger
  takes or refuses it. billing's events go the same way (`tx.getEventsAtLeastOnce()`). Nothing calls a
  delivery: the commit does.
- **A payment is a uuid with append-only status rows** (`payment_transaction`, a trigger refuses updates
  but the receipt id). Its status is its latest row. Anything that acts on a status locks the payment
  first (`tx.getLatestRowLocked` inside `storage().write`).
- **The storage is the only door to the data**: one class, `BillingStorage` (`src/storage/`), whose
  members are every read, and its transaction, `BillingTx`, whose members are everything done inside
  `storage().write(...)` (locks, appends, at-least-once calls, the reads that must see the transaction). It is
  written by AI and performance-tested (one header and one `.cpp` each, however large; helpers in
  `storage/detail/`), and it always takes and returns the generated models of the spec (`…Data`, requests),
  strong types and enums. Business code never sees SQL, a table, a row or sqlpp11; a new query is a new
  member.
- **Every call to another system goes through a generated client** of a spec in `protocol/spec/clients/`;
  a provider's authentication is its transport (`SigningTransport`), never code around the client.
- **Every webhook checks its provider's signature over the request as received** (the `request`
  parameter), before it reads anything else. Webhooks and their signature checks are members of the
  provider's integration (`PspIntegration`'s `checkDepositSignature` / `depositWebhook` and the
  withdrawal pair); the handler calls the service's `depositWebhook` / `withdrawalWebhook`, which finds
  the integration and calls its `receiveDepositWebhook` / `receiveWithdrawalWebhook`, which runs the check
  first.
- **`TODO(billing):` marks every known bug and every deliberate change from account_service**, with the
  old code's file:line. Keep the list true: fixing one removes its marker.
- boxpp's rules apply in full (`../../CLAUDE.md`, `.claude/rules/`): no throw, no crash, models not
  structs, enums from YAML, strong types, one thing per file.
