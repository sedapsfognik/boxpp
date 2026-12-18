# billing_service — handover

The decision log of the port (started 2026-12-14). Every decision taken without the owner is here, with
the alternative not taken, so it can be reversed. Newest questions at the top of "Open".

## Security problems in today's account_service (production, not only the port)

Found while reading the old code. They are live today; the port fixes them, but account_service still has
them until billing replaces it.

| # | Where today | What | In billing |
| --- | --- | --- | --- |
| S1 | `P2PayPp.cpp:283` | P2Pay's webhook signature check is **inverted** (since 2023-11): any unsigned webhook passes, valid ones fail. The `searchRequestId` is in the player's payment URL, so a player can approve their own pending P2Pay deposit without paying. P2Pay is **active**. | Verified properly |
| S2 | `TestsPspAPI.cpp:255-452` | `POST /public/testpp/deposit_webhook` is public and unauthenticated and credits the amount in its body to any pending deposit (any provider); a player can open a Test-provider deposit themselves (no active check). | On the admin server, behind the API key |
| S3 | `TestsPspAPI.cpp:454-611` | `POST /public/testpp/withdrawal_webhook` is public and takes `player_id` and `funds` from the body. | Same |
| S4 | `DepositAPI.cpp:1042-1109`, `InternalPp.cpp:224-332` | `POST /public/internal/deposit_webhook` is public and approves any link-generated deposit by uuid, of any provider. | Same |
| S5 | `KvitumPp.cpp:357-358` | A Kvitum callback with `is_test=true` is checked against the hard-coded key `"DummySecretKey"`: anyone can credit a pending Kvitum deposit (Kvitum is archived, but nothing checks that). | `is_test` only with `allow_test_mode`, with the configured key |
| S6 | `DepositAPI.cpp:344-381` | `is_bot` from the player's own request skips every deposit limit (Ludoman, responsible gambling, provider bounds, global limits). | Only on the admin endpoint |
| S7 | every provider webhook | The duplicate check reads the latest row without a lock: two concurrent "approved" webhooks credit twice. | The payment is locked |

Whether an ingress in front of account_service blocks S2-S4 could not be checked from the code.
**Recommended now, independently of this port:** fix S1 in account_service, and block S2-S4 at the
ingress.

## Decisions taken during the port

| # | Decision | Alternative not taken | Why |
| --- | --- | --- | --- |
| D1 | billing **imports the ledger's spec** at configure time (`cmake/BillingProtocol.cmake` composes one spec tree: the ledger's models/enums/types, its service as a client only) | Copy the specs; a shared spec package now; `IMPORTS` in boxpp's CMake | No drift, no change to boxpp's contract or to the ledger's tree while its performance work runs. The function is written to move into boxpp as is (DESIGN §3, §7). |
| D2 | **Third-party APIs are service specs** in `protocol/spec/clients/`, called through boxpp's existing client generator; authentication is a **signing transport** per provider | Hand-written HTTP per provider; a new "client spec" dialect | No generator change; the provider-agnostic generated client stays; signing is one small class. Gaps (form bodies, response headers, raw error bodies) are `TODO(boxpp)`. |
| D3 | **boxpp change: the `request` handler parameter** (`BOXPP_HTTP(Service, boxpp::HttpRequest request, …)`), five lines in `HttpRouteMacros.hpp` + `RouteMacros.hpp`, documented in `.claude/rules/service-runtime.md` | Hand-registered routes for webhooks; signatures over re-serialised models | Webhook signatures are over the raw bytes (Payplace) or every received form field (UnityFinance, Interkassa); a model can't give those back. **Needs the owner's yes** (CLAUDE.md "design first"). |
| D4 | **Outboxes** (superseded by D21: boxpp's at-least-once calls): `ledger_posting` (written with the status row, posted right after commit, retried by chron) and `event_outbox` | Post to the ledger inside the billing transaction; post first, then write | Two databases can't share a transaction; the ledger's idempotency key makes retries safe. |
| D5 | The **public server is behind an API key** and the player is in the path; the caller (gateway / account_service) authenticated the player and checked Deposit/Withdraw permissions | boxpp JWT on billing | Today's tokens are opaque sessions in account_service's Redis; boxpp's JWT is a different format. Billing doesn't own sessions. |
| D6 | **account_service API for player data** (`clients/AccountServiceApi.yaml`: profile, limit check) | Billing reads account_service's tables; billing owns copies | Database per service. **The endpoints don't exist yet**: billing can't take a deposit until account_service has them. |
| D7 | **Currencies are the ledger's ISO 4217 numbers** (USD 840, not today's 3) on billing's API and in its database | Today's ids | One currency vocabulary with the ledger. The gateway (or the data move) maps today's ids. |
| D8 | The ledger's **public and admin servers are two configured endpoints** (`ledger`, `ledger_public`) | One | They have different ports and keys. |
| D9 | Errors are boxpp's `{"error", "code"}` with **the code's name** (`"DepositLimitError"`), not today's `{"error":{"code":8,"description"}}` | Today's shape | boxpp's Error is fixed. A gateway maps names to today's numbers if old apps need them. |
| D10 | Today's generic **500s are 503** (Internal/Unavailable) | 500 | boxpp keeps 500 for itself (a handler that throws); a spec can't declare it. |
| D11 | **PRM decline / Risk reject withhold** the money in the ledger (`WithdrawalWithheld`): it stays the player's, unplayable | Today's confiscation (pending − amount, gone) | The ledger's own decision (COMPATIBILITY.md); the money must go somewhere in a double-entry ledger. |
| D12 | A **withdrawal request posts to the ledger and waits** for it; a refusal (insufficient funds) writes the failed row | Today's unlocked balance check | The ledger is the balance. When the ledger is down the request stays pending in the outbox (TODO: decide whether to refuse instead). |
| D13 | **psp updates in place** | Today's archive-and-insert with a new id (bug B12) | The new id breaks the enum mapping. |
| D14 | **Exchange-rate cache per process** (same TTL) | Redis | Billing has no Redis; add one when several replicas need one rate. |
| D15 | **Provider settings in BillingSettings.psps** (the settings JSON's `service` section; config/billing.json until stage 2, D18), one optional block per provider (a provider without one refuses) | All required | Archived providers needn't be configured. |
| D16 | **Pushed to the public boxpp repo** on the owner's word ("push, I want to see the concept", 2026-12-14), on top of `feature/ledger-performance` | Keep it local; a private repo | The owner's choice, as for the ledger. It publishes the providers' integrations (endpoints, field names, signature schemes) and the security findings above; no secret values (scanned before the push). |
| D17 | **Stage 1 of boxpp's one service shape** (docs/proposals/SERVICE_ARCHITECTURE.md): `BillingService` (src/service/BillingService.hpp, over the generated `BillingServiceBase`) holds what `billing::Billing` held as members, built in its constructor, and has one method per endpoint and chron job; handlers take `BillingService& service` and answer `Result::of(…)`; `src/glue/` (`app()`, `configure()`, the answers, the webhook dispatch) is gone; `BillingFailure`/`BillingFailureKind`/`billing::ServiceResult` are `boxpp::ServiceError`/`ServiceErrorType`/`ServiceResult` (PspFailed is BadGateway). Every status and error code is today's: the methods fold a failure's kind into the kind boxpp answers with the endpoint's status (`as400Or503`: NotFound and BadGateway answer 400, Internal 503; `as503`, `as404Or503`, `as400Or502Or503`, `as400`) | Let boxpp map each kind (NotFound 404, Internal 500): the statuses would change on most endpoints | Behaviour unchanged in this stage. billing.json stays a second file (now a member, `serviceSettings()`); stage 2 moves it into the spec. Domain code keeps `std::optional<boxpp::ServiceError>` for an operation with no value; the service method answers it as `ServiceResult<void>`. |
| D18 | **Stage 2 of boxpp's one service shape**: billing's settings are its spec's `settings: BillingSettings` (the settings JSON's `service` section, checked with the resources by `BillingService::validate()` before the service exists; config/billing.json and main's second argument are gone); the ledger (admin and public), account_service and the exchange-rate API are `resources.clients` with `client/<name>` keys, built by the generated base over the one `clientTransport()` (their settings entries replace `ledger`, `ledger_public`, `account_service`, `exchange_rate_api_url`/`_key`; account_service's X-Auth-Token is `api_key_header`, its spec's endpoints `authorization: api_key`); `LedgerPort`, `PlayerDirectory` and `Exchange` take the clients by reference. The providers' API clients stay hand-built in `psps/` over `clientTransport()`: each provider's settings block is optional (D15) and most wrap the transport in a signing one, which a client resource (always required, an API key at most) can't express. The status folds (D17) stay | Keep billing.json; hand-built clients | Behaviour unchanged: the same calls, headers, timeouts and answers. The exchange-rate API is unconfigured when its entry has no api_key or the INVALID_EXCHANGE_RATE_API_URL address, as before. |
| D19 | **boxpp's `auth:` and lowercase headers** (owner, 2026-12-15): billing's public and admin endpoints each have `auth: key(header x-auth-token)`, health and the providers' webhooks none; account_service's endpoints `auth: key(header x-auth-token)`, the exchange-rate API's `auth: key(query access_key)` (the `access_key` field left `ExchangeRatesQuery`: the client adds it from its settings' api_key). Every header billing sets or reads is lowercase (`authorization`, `ik-api-account-id`, `x-token`, `content-type`, `accept`, `x-signature`…) | `x-api-key` for billing's own endpoints | boxpp used to accept either X-API-Key or X-Auth-Token; one place is now named per endpoint, and today's callers (backoffice, bots, account_service) send X-Auth-Token. HTTP header names are case-insensitive: nothing changes on the wire. |
| D20 | **Clients are built from their settings** (owner, 2026-12-15): `BillingSettings` names the ledger's two servers, account_service and the exchange-rate API as boxpp `ClientSettings` fields (`ledger_admin`, `ledger_public`, `account_service`, `exchange_rates`, in the settings JSON's `service` section); `BillingService` holds their generated clients as `const` members built in its constructor over `clientTransport()`, and `LedgerPort`, `PlayerDirectory` and `Exchange` take them by `const` reference. The PSPs' clients are built from `getPspClientSettings(url, timeout)` over their signing transports | `resources.clients` + `client/<name>` keys (D18, removed by the owner) | One way to make a client; a missing entry still fails the settings' validation before the service exists. Behaviour unchanged. |
| D21 | **The settings are one model** (owner, 2026-12-15, docs/proposals/SETTINGS.md): `BillingSettings` derives from the generated `BillingServiceSettingsBase` (`public_http`, `admin_http`, `callbacks_http`, `billing_postgres`, `events_rmq`); the settings JSON is that model, flat (no `service` section, no named lists) and refuses unknown keys; `main()` reads it and builds `BillingService(const BillingSettings&)`; `settings()` replaces `serviceSettings()` | The generic `Settings` + `validate()` | One model is the proof the settings are complete; a misspelt resource is a read error. Behaviour unchanged; the settings file's shape changed. |
| D22 | **At-least-once calls replace billing's outboxes** (owner, 2026-12-15, ../../docs/proposals/OUTBOX.md): every ledger posting is `tx.getLedgerAtLeastOnce(payment).httpAdminPost…({request})` (LedgerRequests returns a `LedgerPosting` that `payments::record` writes with the row; the payment's uuid is the ordering key) and every event `tx.getEventsAtLeastOnce().publish(exchange, routingKey, json)`, both rows of boxpp's `boxpp_outbox`, delivered by boxpp right after the commit (`SqlTransaction` begun with BillingService's `boxpp::Outbox`) and retried by boxpp's own job (`BillingSettings.outbox`: interval 500 ms (2 s before #40), batch 100, lease 30 s). The ledger's 207 is judged by `ledger/LedgerVerdicts` (Posted/AlreadyPosted/NothingToPost delivered, Unavailable/RetryTransaction retried, the rest refused, as `LedgerPort::post` did); `BillingService::onRefused` closes a refused withdrawal hold (`withdrawals/RefusedHold`). Gone: `ledger_posting`, `event_outbox` (migration `…_at_least_once`), `LedgerOutbox` (deliver, deliverFor, deliverPending), `LedgerPort::post`, `chron/ledger_outbox`, `chron/event_outbox`, the models, enums and types only they used. **No data is moved: nothing is in production.** `BillingTx` holds the ledger admin client and the `events` connection to make the two forms (`storage/`), so the 35 call sites that build a posting from a row stay as they were | Pass `BillingService&` (or the clients) to every function that records a row: ~60 call sites that take only `settings` | Changes in behaviour, all small: (1) a hold the ledger refuses at once is closed by `onRefused` like a late one, so its row's response is "the ledger refused the hold: <reason>" instead of `settleRequest`'s "not enough money of type …" text (settleRequest reads that row back and answers today's Internal failure, its log text built as before); (2) a commit delivers only the calls it wrote: older pending postings of the same payment wait for the retry job (deliverFor sent them too); (3) a 4xx from the ledger other than 401/403/408/429 is refused (boxpp's default; before, any non-207 was retried), a 401/403 is retried; (4) `chron/ledger_outbox` (5 s) and `chron/event_outbox` (2 s) are one job, every `outbox.interval`, and like every chron job it runs only where `base.chron_enabled`; (5) the event's routing key and payload are no longer limited to the old columns' sizes. Every TODO(billing) is kept (the deposit hold/release/refund/charge-back one moved to LedgerRequests.hpp; settleRequest's two stay). |
| D23 | **The storage answers `boxpp::StorageResult`** (boxpp's generic storage, 2026-12-16): every `BillingTx` and `BillingStorage` read or write answers `StorageResult<T>` (`StorageResult<void>` for a write with no value); business code keeps the `StorageResult` (`const boxpp::StorageResult<T> rows = tx.…;`) and turns only a failure into its ServiceResult's (`boxpp::ServiceResult<T>::ofError(boxpp::errorOf(rows))`, 2026-12-16: wrapping each call in `ServiceResult<T>::of(…)` copied every value), `ServiceResult<T>::of(tx.…)` only where the call is the whole answer, `write`/`read`/`writeStatus` stay ServiceResult; a stored row its model refuses is `StorageErrorType::Corrupt` (Internal, as before), a row the code expects but doesn't find (an insert with no row back, `updatePsp` without its rows) `Unavailable` (now Unavailable, was Internal) | Keep `ServiceResult` in the storage | boxpp's rule (`service-runtime.md`, "Storage"): every storage answers in StorageResult and the service maps it with `asServiceError()` |
| D24 | **Every failure answers its own status; no folds** (owner, 2026-12-18, ../../docs/proposals/ERROR_MACROS.md 12–17): the spec declares 400, 404, 409, 502 and 503 service-wide, and an operation's failure reaches the client with the status its kind maps to. `as400Or503`, `as400Or502Or503`, `as404Or503`, `as503`, `as400` and `answered(outcome, fold)` are gone, and so are `PlayerDirectory` and `LedgerPort`: the operations call the account_service and ledger clients through `TRY` / `OR_404` (a failed call 502, its refusal 500). Changed from today's API: a missing record (player, transaction) 404 where it was 400, a state conflict 409, the ledger or account_service failing 502 where it was 503, an internal failure boxpp's 500 where it was 503; the 28 explicit `OR_400` "not found" answers stay 400 until their endpoints move. The two reads, `GET /transactions/{uuid}` and its receipt id, answer `200` with `null` for no payment or no receipt yet (a read answers null, a command on a missing record 404: ../../.claude/rules/spec-dialect.md, "Decided"), where today's answer 400 and 404. Not taken: keeping the folds (they hid the status, rule 1 of the proposal). |

## End-to-end and load test (2026-12-16, taken while the owner was away)

The owner asked for test PSPs that emulate today's providers and a load test of billing connected to the ledger
on DigitalOcean, the whole cycle (Terraform, deploy, the ledger link, performance), with decisions recorded for
later. Branch `feature/billing-load`, PR #26. Results are in PR #26's description.

| # | Decision | Alternative not taken | Why |
| --- | --- | --- | --- |
| L1 | **The test PSPs are a separate fake server** (`tests/psp_emulator`) that billing's real integrations call, not new `PspIntegration`s inside billing | "Test" integrations in billing, like PspId 6 | Only an outside fake exercises billing's real provider code: the generated clients, the signing transports, the webhooks' signature checks, the status mapping. |
| L2 | **Python (aiohttp) for the PSP emulator**, its signatures tested on billing's own C++ test vectors | A boxpp service generated from `protocol/spec/clients/*.yaml` | Webhooks need the providers' signing schemes and raw bodies; a fake is test tooling, written in an hour and changed often. The client specs stay the one contract; a boxpp server of them is a good later step (they'd be proven from both sides). |
| L3 | **Emulated: the providers live today** — P2Pay (9), Payplay (16), FourBill Pix (13) and Mercado Pago (17), Payplace IBAN (18) and Apple/Google Pay (20) | The 8 archived ones; Payplace Card (19, archived, a chron preauth flow) | The test is of what runs in production. |
| L4 | **The PSP emulator also fakes account_service** (profile with KYC, a limit check that allows all), **the exchange-rate API** and account_service's events consumer | Deploying account_service | Its billing endpoints don't exist (D6); billing can't take a deposit without them. The events queue proves billing's events leave. |
| L5 | **Outcomes are picked by the payment's id** (md5 bucket: 5 % declined, 5 % final webhook sent twice), the deposit link says `outcome=…` | Random, or k6 telling the PSP emulator | The load test knows what each flow must end in, so it checks every one. |
| L6 | **Realistic flows**: pending statuses before the final one, webhooks after the provider's answer with a delay (0.3–0.5 s), retried on 5xx | Final webhook at once | That's what billing gets in production, and the order matters (a payout's call runs inside billing's approval transaction). FourBill's pending nudge is off in the load runs (F1). |
| L7 | **Deposits in USD; `tests/load/seed.sql` adds Payplace's USD hints** (18, 20) | UAH deposits | Every provider converts from the base currency only (`Exchange::getFromBaseToPsp`); the seeded Payplace hints are UAH only, so a USD deposit is refused. See Q7. |
| L8 | **One template for the PSPs' settings** (`tests/load/psps.json.tftpl`) rendered for billing and the PSP emulator: by `local_settings.py` locally, by Terraform's `templatefile` on DigitalOcean; secrets and P2Pay's EC key pair made at deploy time | Two copies | The keys and URLs can't drift; no secret is committed. |
| L9 | **Billing gets its own managed PostgreSQL** (`ledger-staging-billing`, db-s-2vcpu-4gb, ~$60/month) in the ledger's VPC, and its own RabbitMQ in namespace `billing`; billing runs in the ledger's DOKS cluster | Billing's database on the ledger's cluster | A database per service (boxpp's rule), and the same plan as the ledger's so a load test shows which saturates first. **Destroy it after the tests** unless it is wanted (`infra/digitalocean/README.md`). |
| L10 | **Billing's stacks read the ledger's** (`terraform_remote_state`: the cluster, the registry, the ledger's endpoints and API keys) | One stack for both | The services are deployed apart and connected by outputs, as two teams would. |
| L11 | **Images from a GitHub workflow** (`billing-image.yml`: billing-service and psp-emulator, amd64) | Building on the Mac | The Mac is arm64 (as for the ledger). |
| L12 | **The ledger on staging moved to 4f7cd35** (develop's ledger, the same code as this branch) and its cloud stack's outputs were refreshed (the old `name` in DbSettings made the new image refuse its settings) | Keep 6bba100 | Billing's ledger client is generated from the ledger's spec at this commit. |
| L13 | **Fixed in boxpp**: `service-environment` and `local-environment` didn't parse since #19 (`merge(list..., {...})`) | — | No service could be planned from develop. |
| L14 | **One environment, neutral names, state in Spaces** (2026-12-16, the owner's request): the cluster, VPC and registry moved out of the ledger's stack into `examples/environment/digitalocean` (`boxpp-staging`, registry `boxpp`); a database is `<environment>-<resource>` (`boxpp-staging-billing`, replacing L9's `ledger-staging-billing`); every stack's state is in the Spaces bucket `boxpp-terraform`, locked; Terraform 1.17.3. Staging moves by being recreated under the new names | Rename in place | DigitalOcean can't rename a database or a registry, and the cluster's owner had to change: billing's database was named after the ledger because the ledger's stack made the environment. The naming rule and the order are `examples/environment/digitalocean/README.md`. |

Results on DigitalOcean (fra1, 2026-12-16; the ledger at 4f7cd35, billing and the PSP emulator at 62e8660; 3 shared-CPU
2-vCPU nodes; billing 2-3 pods of 300m, 48 threads per server, 28 connections; both databases db-s-2vcpu-4gb). A flow is
one player: a deposit (six PSP variants), and for half of the approved ones on payout PSPs a payout; ~7 requests a flow, the k6
polls of billing and the ledger included. Capacity is the highest rate where every operation's p99 stays under 1 s with no errors.

| Flows/s | Requests/s | Checks | Deposit p50 / p99 | Withdrawal p99 | Approval p99 | Deposit settled p50 / p99 (webhooks included) | Ledger behind billing p50 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 2 (16 threads, 12 connections) | 14 | 100 % | 70 / 262 ms | 284 ms | 192 ms | 0.93 / 1.46 s | 5 ms |
| **10** | **72** | **100 %** | **87 / 325 ms** | 294 ms | 212 ms | 0.88 / 1.49 s | 5 ms |
| 15 | 108 | 99.98 % (F8) | 133 ms / 1.44 s | 1.18 s | 948 ms | 1.07 / 2.80 s | 6 ms |
| 20 | 142 | 100 % | 134 ms / 1.51 s | 1.18 s | 1.06 s | 1.09 / 2.98 s | 6 ms |
| 25 (16 threads) | 101 | 99.0 % | 4.6 / 14.2 s | 14.1 s | 1.48 s | collapse: /health timed out, pods taken out | 6 ms |

With F6 fixed (boxpp PR #28, billing image ff2ae8b; the same settings), the same runs:

| Flows/s | Requests/s | Checks | Deposit p50 / p99 | Withdrawal p99 | Approval p99 | Deposit settled p50 / p99 | Events delivered / received |
| --- | --- | --- | --- | --- | --- | --- | --- |
| **20** | **141** | **100 %** | **95 / 657 ms** | **598 ms** | **495 ms** | 0.92 / 1.93 s | 26 680 / 26 680 |
| 30 | 211 | 99.99 % (one payment settled after 30 s) | 356 ms / 1.80 s | 1.48 s | 1.14 s | 1.31 / 3.05 s | — |
| 40 | 130 (falling behind) | 99.77 % | 6.6 / 21.5 s | 19.8 s | 4.5 s | collapse | — |

- **Billing's capacity on this staging: ~20 flows/s (~140 requests/s) at p99 < 1 s with F6 fixed** (~10 flows/s
  before: the race cost latency as well as events); it stays correct to 30 flows/s and collapses at 40.
- **The ledger is not the limit**: billing's postings reach it 5-6 ms after billing's commit at every rate, and its
  balance reads stay at 4-9 ms median (it took ~640 requests/s of its own load test on the same database).
- **Nor are the databases, billing's CPU or the PSP emulator**: billing's statements run in under 2 ms each and no session
  waits in PostgreSQL under load; billing's pods use 0.2-0.45 CPU; the PSP emulator 0.15. A deposit is 60-86 ms at idle and
  ~30-40 database round trips (F5) plus 3-4 HTTP calls, all on the request's thread; under concurrency the time goes to
  waiting inside billing (its threads, its 28 connections held across deliveries, the shared CPU of one node that holds
  all its pods). boxpp has no metrics or tracing to say which: per-stage timing of a request is the next step (Q10).

Findings (not fixed here: the port keeps today's behaviour, and boxpp's runtime changes want the owner's design):

- **F1 (high) — FourBill Mercado Pago credits a negative amount after a pending nudge** (`FourBillDepositWebhook.cpp`,
  `recordStatus`, bug 7 kept from `MP.cpp:590-599`). The fee in ARS cents is converted as USD: $40 → the approved row is
  −311 831 cents with a 316 130 fee; the webhook answers 200, the player sees "approved", and **no ledger posting is
  written**. Pix is credited 3 493 instead of 4 000. Whether today's FourBill sends a pending callback decides if
  production has it now.
- **F2 (high; fixed in PR #31, the owner's go-ahead 2026-12-16) — RabbitMQ.** A boxpp service whose broker refuses the first connection (still starting) never connects
  again (both the ledger's `payments` and billing's `events`), and billing's outbox then marks every event
  `Delivered` (`RmqClient::publish` answers true on a dead channel): 37 of 37 events lost in the first local run, silently.
  Publishing to an exchange nobody declared closes the channel the same way; billing declares none (the PSP emulator's
  account_service consumer does here).
- **F3 — Payplay's `DECLINED` deposit webhook is refused** (400 IncorrectDepositWebhookStatus): a declined top-up stays
  open in billing for ever.
- **F4 — Payplace IBAN payouts go only to the deposit's sender IBAN** (`WithdrawalCardNotMatchingDeposit` otherwise):
  correct, noted because the load test had to learn it.
- **F5 — every at-least-once call is delivered in a transaction of its own, on the request's thread.** A flow (a deposit,
  half of them a payout) writes 5.7 status rows and 10.6 calls (9 events, 1.6 ledger postings), so billing commits ~28
  times per flow and a deposit request makes ~30-40 database round trips (60-86 ms on DigitalOcean at idle, of which the
  statements' own execution is under 2 ms). Delivering a commit's calls in one transaction, or publishing the events
  before marking them, would cut a third of the commits and most of a deposit's latency.
  **Addressed (2026-12-16, PRs #39 and #40):** boxpp's outbox is now the standard transactional outbox. A call is one
  INSERT in the business transaction and its writer's for `outbox.lease` (30 s); the commit's thread sends it right
  after COMMIT with no connection held, and deletes it by id once delivered. The retry job is a polling relay (every
  500 ms, was 2 s) for retries, a writer that died, and calls written behind a pending one of their payment. On
  staging (3 pods): 50 flows/s completed in full (was 31) with deposits 242 ms median / 2.6 s p99 (was 5.8 s / 28 s),
  and no connection left `idle in transaction`. The ceiling is now billing's 2 vCPU database (~70 flows/s saturates it),
  where the outbox's INSERT and DELETE are about half the statement time: ~10.5 calls per flow, ~9 of them events.
- **F6 (critical, boxpp; fixed in PR #28, the owner's go-ahead 2026-12-16) — `RmqClient::publish` is called from every request thread with no synchronisation**, while
  AMQP-CPP's channel belongs to its libevent loop thread. Under load the frames interleave: RabbitMQ closes the connection
  (`UNEXPECTED_FRAME - expected content header for class 60`, once per billing pod within minutes at 10-25 flows/s), and
  with F2 the pod never reconnects and its outbox marks every later event `Delivered`: 71 997 events marked delivered,
  ~2 600 received. A data race is undefined behaviour (the "No crash" rule). Fix: hand each publish to the loop thread
  (a libevent user event or `event_base_once` with the message, the caller waiting for it), answer false when the channel
  is closed, and reconnect with backoff. Every service publishing from handlers has it (the ledger publishes from its
  consumers, on the loop thread, so it is safe there).
- **F9 — a deposit's link row can land after the provider's webhook** (found 2026-12-16 at 70 flows/s with 4
  connections a pod; 3 of ~9 500 flows, all FourBill). The deposit request records `DepositLinkGeneratedByPaymentProvider`
  after the provider's answer, in a transaction of its own that neither locks the payment nor checks its latest row
  (`FourBillDeposits.cpp` `recordAfterRequest`, kept from today's TransactionGuard per updateBalance). When the
  provider's webhook is faster than the request's second transaction, the rows go REQUESTED → APPROVED (or DECLINED) →
  LINK: the payment, approved and booked in the ledger, reads as pending for ever. Payplay, InsideEx, MonoFop and Kvitum
  write their link row the same way. The fix is billing's own rule: lock the payment (`tx.getLatestRowLocked`) and append
  the link row only while the latest row is still the request. Not fixed here: it changes today's behaviour (a
  TODO(billing) with the old code's file:line) and wants the owner's go-ahead.
- **F8 — a pod the HPA removes drops requests on kept-alive connections** (3 requests answered nothing at 15 flows/s, all
  at the instant a billing pod stopped): the client's next request on a connection the stopping server closes fails. The
  ledger has the same shape. A stopping server should answer `connection: close` on every connection before it stops
  accepting (and the pre-stop pause cover the Service's catch-up), or clients retry idempotent requests.
- **F7 — a repeated decline webhook makes the ledger refuse the return** (`idempotency key …:withdrawal_returned was used
  for a different request`, 6 in the first DigitalOcean runs): billing writes a second decline row, whose posting has the
  same key and another `state_row_id`. The money is right (the first return posted) and `onRefused` ignores returns, but
  the outbox holds refusals that are really repeats: the posting of a repeated decline should be the first one's, or
  none.

## Owner's review notes (2026-12-14, during the port)

- Done: `ProviderTxId` → `PspTxId`, `ProviderName` → `PspName`, `FeeRatio` → `PspFeeRatio`;
  `TelegramUserId` minimum 1; patterns on `IpAddress`, `Url`, `EmailAddress`; `LogoUrl` dropped, the
  field is `logo_url: optional<Url>` (column `logo_url`).
- Pending, one mechanical pass after the porting agents finish: the enum `PspId` → `PspId`, in
  billing **and the ledger** (the ledger owns it: its spec, `ProtocolTypes.hpp` and 15 C++ lines). Field
  names (`psp_id`, the ledger's `provider`) are unchanged. Expect a small conflict with
  `feature/ledger-performance`.

## Open questions

- Q1 (D3) Is the `request` parameter kind acceptable in boxpp? If not: a `raw::` body encoding?
- Q2 (D6) Who builds the account_service endpoints, and should the limit check (Ludoman logs the player out)
  stay there?
- Q3 Where do the deposit promo, deposit bonus accrual and player deposit-limit usage on approval go? Today
  they happen inside the approval's transaction (`BalanceController.cpp:1044-1051`); here account_service
  would consume `PaymentTransactionRecorded`.
- Q4 Should the archived providers (InterKassa, GumBallPay, Kvitum, MonoFop, InternalCrypto, UnityFinance,
  InsideEx, PayplaceCard) be ported at all? They are, as asked; deleting them is cheap.
- Q5 (D16) The security findings (S1-S7) are public with this branch: fix S1 in account_service first?
- Q6 (F1) Fix FourBill's fee conversion now (it is a money bug), or keep today's behaviour until the port is live?
- Q7 (L7) Should Payplace get USD hints for real (every deposit is requested in USD), or should deposits be requested
  in the PSP's currency?
- Q8 (F2) boxpp's RabbitMQ: reconnect with backoff, and a publish on a dead channel answered as not delivered (so the
  outbox retries)? And should a service declare the exchanges it publishes to?
- Q9 (L9) Keep billing's staging database after the load test, or destroy it?
- Q10 (F5) Per-stage timing of a request in boxpp (the handler's calls to its database, clients and outbox), to find where
  billing's time goes under load: a log line per slow request, or metrics?
- Q11 (F6, F2: done, PRs #28 and #31) The publish race is fixed and a lost connection comes back by itself. Both
  RabbitMQ pods killed during a 15 flows/s run on DigitalOcean: billing and the ledger reconnected in 32 s (the broker
  took ~30 s), every k6 check passed (31 803), deposit p99 590 ms, the outbox redelivered the 4 094 events refused
  meanwhile; 7 of 24 331 events were lost (published just before the broker died).
- Q12 (F2, done: PR #31, with the owner's review there: the client's timings are `RmqSettings` fields) Publishes are
  confirmed: "delivered" means the broker acked it. Both RabbitMQ pods killed at 15 flows/s on DigitalOcean: 0 of 24 334
  events lost, 3 received twice (an ack lost with the connection: at least once), every check passed (32 019). The
  cost: a deposit waits for its events' confirms, median 95 → 202 ms and p99 657 → 855 ms at 20 flows/s, still under 1 s
  (locally the same restart lost 0 of 8 273).
- Q13 (L9) billing's pods kept 22 connections each: 3 pods + a rollout's extra one + chron had to fit the database's ~97
  connections (at 28 a rollout's new pod was refused until an old one stopped). **Answered 2026-12-16 (PR #40):** 4 per
  pod, sized for the 2 vCPU database (about 2 x its cores of active connections), now that a request holds its connection
  only for its statements. At 70 flows/s the database's statement time fell from 972 s to 54 s per run (statements
  15-30x faster: at 22 a pod, up to 44 of 66 sessions queued on LWLock:BufferContent), and a rollout no longer runs out
  of slots. The limit moved to the nodes' CPU (billing, its RabbitMQ, the PSP emulator).

## Moving the data

`ledger_posting` and `event_outbox` (D21) are dropped without moving their rows: nothing is in production.
Not done for the rest. The tables are today's, renamed where noted in the first migration; currencies map to ISO
numbers (D7), `logo` becomes `logo_url` ('' → NULL), `transaction` rows of payment types move to
`payment_transaction` (types 20, 23-27, 33-41, 43-54, 59, 69 stay in account_service).

## Catalogs

`db/billing/migrations/20261215000001_catalogs.sql` was generated from the YAML enums (a Python one-off in
the port's history). A new enum value needs a migration inserting it.
