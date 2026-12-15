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
| D17 | **Stage 1 of boxpp's one service shape** (docs/proposals/SERVICE_ARCHITECTURE.md): `BillingService` (src/BillingService.hpp, over the generated `BillingServiceBase`) holds what `billing::Billing` held as members, built in its constructor, and has one method per endpoint and chron job; handlers take `BillingService& service` and answer `Result::of(…)`; `src/glue/` (`app()`, `configure()`, the answers, the webhook dispatch) is gone; `BillingFailure`/`BillingFailureKind`/`billing::Outcome` are `boxpp::Failure`/`FailureKind`/`Outcome` (PspFailed is BadGateway). Every status and error code is today's: the methods fold a failure's kind into the kind boxpp answers with the endpoint's status (`as400Or503`: NotFound and BadGateway answer 400, Internal 503; `as503`, `as404Or503`, `as400Or502Or503`, `as400`) | Let boxpp map each kind (NotFound 404, Internal 500): the statuses would change on most endpoints | Behaviour unchanged in this stage. billing.json stays a second file (now a member, `serviceSettings()`); stage 2 moves it into the spec. Domain code keeps `std::optional<boxpp::Failure>` for an operation with no value; the service method answers it as `Outcome<void>`. |
| D18 | **Stage 2 of boxpp's one service shape**: billing's settings are its spec's `settings: BillingSettings` (the settings JSON's `service` section, checked with the resources by `BillingService::validate()` before the service exists; config/billing.json and main's second argument are gone); the ledger (admin and public), account_service and the exchange-rate API are `resources.clients` with `client/<name>` keys, built by the generated base over the one `clientTransport()` (their settings entries replace `ledger`, `ledger_public`, `account_service`, `exchange_rate_api_url`/`_key`; account_service's X-Auth-Token is `api_key_header`, its spec's endpoints `authorization: api_key`); `LedgerPort`, `PlayerDirectory` and `Exchange` take the clients by reference. The providers' API clients stay hand-built in `psps/` over `clientTransport()`: each provider's settings block is optional (D15) and most wrap the transport in a signing one, which a client resource (always required, an API key at most) can't express. The status folds (D17) stay | Keep billing.json; hand-built clients | Behaviour unchanged: the same calls, headers, timeouts and answers. The exchange-rate API is unconfigured when its entry has no api_key or the INVALID_EXCHANGE_RATE_API_URL address, as before. |
| D19 | **boxpp's `auth:` and lowercase headers** (owner, 2026-12-15): billing's public and admin endpoints each have `auth: key(header x-auth-token)`, health and the providers' webhooks none; account_service's endpoints `auth: key(header x-auth-token)`, the exchange-rate API's `auth: key(query access_key)` (the `access_key` field left `ExchangeRatesQuery`: the client adds it from its settings' api_key). Every header billing sets or reads is lowercase (`authorization`, `ik-api-account-id`, `x-token`, `content-type`, `accept`, `x-signature`…) | `x-api-key` for billing's own endpoints | boxpp used to accept either X-API-Key or X-Auth-Token; one place is now named per endpoint, and today's callers (backoffice, bots, account_service) send X-Auth-Token. HTTP header names are case-insensitive: nothing changes on the wire. |
| D20 | **Clients are built from their settings** (owner, 2026-12-15): `BillingSettings` names the ledger's two servers, account_service and the exchange-rate API as boxpp `ClientSettings` fields (`ledger_admin`, `ledger_public`, `account_service`, `exchange_rates`, in the settings JSON's `service` section); `BillingService` holds their generated clients as `const` members built in its constructor over `clientTransport()`, and `LedgerPort`, `PlayerDirectory` and `Exchange` take them by `const` reference. The PSPs' clients are built from `pspClientSettings(url, timeout)` over their signing transports | `resources.clients` + `client/<name>` keys (D18, removed by the owner) | One way to make a client; a missing entry still fails the settings' validation before the service exists. Behaviour unchanged. |
| D21 | **The settings are one model** (owner, 2026-12-15, docs/proposals/SETTINGS.md): `BillingSettings` derives from the generated `BillingServiceSettingsBase` (`public_http`, `admin_http`, `callbacks_http`, `billing_postgres`, `events_rmq`); the settings JSON is that model, flat (no `service` section, no named lists) and refuses unknown keys; `main()` reads it and builds `BillingService(const BillingSettings&)`; `settings()` replaces `serviceSettings()` | The generic `Settings` + `validate()` | One model is the proof the settings are complete; a misspelt resource is a read error. Behaviour unchanged; the settings file's shape changed. |
| D22 | **At-least-once calls replace billing's outboxes** (owner, 2026-12-15, ../../docs/proposals/OUTBOX.md): every ledger posting is `tx.ledgerAtLeastOnce(payment).httpAdminPost…({request})` (LedgerRequests returns a `LedgerPosting` that `payments::record` writes with the row; the payment's uuid is the ordering key) and every event `tx.eventsAtLeastOnce().publish(exchange, routingKey, json)`, both rows of boxpp's `boxpp_outbox`, delivered by boxpp right after the commit (`SqlTransaction` begun with BillingService's `boxpp::Outbox`) and retried by boxpp's own job (`BillingSettings.outbox`: interval 2 s, batch 100). The ledger's 207 is judged by `ledger/LedgerVerdicts` (Posted/AlreadyPosted/NothingToPost delivered, Unavailable/RetryTransaction retried, the rest refused, as `LedgerPort::post` did); `BillingService::onRefused` closes a refused withdrawal hold (`withdrawals/RefusedHold`). Gone: `ledger_posting`, `event_outbox` (migration `…_at_least_once`), `LedgerOutbox` (deliver, deliverFor, deliverPending), `LedgerPort::post`, `chron/ledger_outbox`, `chron/event_outbox`, the models, enums and types only they used. **No data is moved: nothing is in production.** `BillingTx` holds the ledger admin client and the `events` connection to make the two forms (`storage/`), so the 35 call sites that build a posting from a row stay as they were | Pass `BillingService&` (or the clients) to every function that records a row: ~60 call sites that take only `settings` | Changes in behaviour, all small: (1) a hold the ledger refuses at once is closed by `onRefused` like a late one, so its row's response is "the ledger refused the hold: <reason>" instead of `settleRequest`'s "not enough money of type …" text (settleRequest reads that row back and answers today's Internal failure, its log text built as before); (2) a commit delivers only the calls it wrote: older pending postings of the same payment wait for the retry job (deliverFor sent them too); (3) a 4xx from the ledger other than 401/403/408/429 is refused (boxpp's default; before, any non-207 was retried), a 401/403 is retried; (4) `chron/ledger_outbox` (5 s) and `chron/event_outbox` (2 s) are one job, every `outbox.interval`, and like every chron job it runs only where `base.chron_enabled`; (5) the event's routing key and payload are no longer limited to the old columns' sizes. Every TODO(billing) is kept (the deposit hold/release/refund/charge-back one moved to LedgerRequests.hpp; settleRequest's two stay). |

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

## Moving the data

`ledger_posting` and `event_outbox` (D21) are dropped without moving their rows: nothing is in production.
Not done for the rest. The tables are today's, renamed where noted in the first migration; currencies map to ISO
numbers (D7), `logo` becomes `logo_url` ('' → NULL), `transaction` rows of payment types move to
`payment_transaction` (types 20, 23-27, 33-41, 43-54, 59, 69 stay in account_service).

## Catalogs

`db/billing/migrations/20261215000001_catalogs.sql` was generated from the YAML enums (a Python one-off in
the port's history). A new enum value needs a migration inserting it.
