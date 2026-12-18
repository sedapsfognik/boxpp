# billing_service — design

Status: **proposal, written 2026-12-14 for the owner's review.** The port in this folder follows it,
so the decisions below are already in the code; every one of them is listed in
"Decisions to review" at the end, with the alternative that was not taken.

billing_service is account_service's payment-provider code (`services/account_service/api/…/deposit/`:
deposits, withdrawals and the 14 provider integrations), moved out into its own boxpp service. The
goal of this first version is **the same behaviour as today**, bugs included, with every bug and
improvement found on the way marked `TODO(billing):` at the place it lives. Polishing comes after.

## 1. What each service owns

| Service | Owns | Never does |
| --- | --- | --- |
| **ledger_service** | Money: every balance, every movement, as journal entries. The PSP clearing accounts. | Talk to a provider; know a deposit's lifecycle; limits. |
| **billing_service** | The payment's lifecycle: payment transactions and their states, the provider catalog and its configuration (limits, fees, hints, currencies), players' payment methods and KYC/AML cards, withdrawal approvals (PRM, risk manager), exchange of currencies for providers that need it, and every call to and from a provider. | Hold a balance. Every balance effect is a ledger posting. |
| **account_service** (today's platform) | Players, KYC status, bonuses and promo, notifications, the rest. | After the move: deposits and withdrawals. |

The rule that falls out of it: **billing decides, the ledger books.** A deposit approved by a
provider is a billing state change *and* a `POST /deposit/approve` to the ledger; billing never
computes a balance, and it asks the ledger (`GET /players/{id}/balances`) when it must know one
(a withdrawal's available amount).

## 2. The dependency graph

```
             players / poker_app                 backoffice
                    │ JWT                             │ API key
                    ▼                                 ▼
             ┌──────────────── billing_service ─────────────────┐
             │ http/public     http/admin     http/callbacks     │◀── provider webhooks
             │ postgres/billing                                  │    (signed, no API key)
             │ chron/*   (expiry, provider polling); boxpp_outbox  │
             └──┬────────────────────┬──────────────────────┬───┘
   generated    │ LedgerService       │ <Provider>Api        │ rabbitmq/events
   C++ clients  │ AdminClient,        │ ApiClient × 14,      │ (BillingEvent family:
                │ PublicClient        │ through a signing     │  DepositApproved, …
                ▼                     │ HttpTransport         ▼  for account_service:
          ledger_service              ▼                      promo, notifications)
                                payment providers
```

- billing → ledger: **HTTP, through the ledger's own generated C++ client**
  (`LedgerServiceAdminClient` for postings, `LedgerServicePublicClient` for balances). No
  hand-written request, no copy of a ledger model.
- billing → providers: **HTTP, through clients generated from our own spec of each provider's
  API** (section 4).
- providers → billing: webhooks on billing's `callbacks` server, one endpoint per provider, their
  bodies being models from the same provider spec. Each is a member of the provider's integration, as
  its signature check is (`PspIntegration`).
- billing → the rest of the platform: events on RabbitMQ (a family `BillingEvent`), so
  account_service keeps its promo and notification logic without billing calling it. Where today's
  code calls account_service internals synchronously (deposit promo, player limits, KYC), billing
  has a port with a `TODO(billing):` saying what must replace it (section 6).

## 3. Specs shared between services: billing imports the ledger's protocol

billing needs the ledger's models twice: to call it (its requests, `Receipt`) and as its own
vocabulary (`Funds`, `MoneyConfig`, `Currency`, `MoneyType`, `PspId`, `PlayerId`,
`PositiveCents`, …). Writing them again would make two `Funds` that drift apart.

**Chosen: billing's protocol imports the ledger's spec folder.** At configure time
`cmake/BillingProtocol.cmake` composes one spec tree in the build folder:

```
<build>/billing_spec/
  models/  enums/  types/      billing's own + every one of the ledger's (one namespace)
  service/BillingService.yaml  billing's service: server code is generated for it
  clients/LedgerService.yaml   the ledger's service spec: only its C++ client is generated
  clients/<Provider>Api.yaml   our specs of the providers' APIs: only clients
```

and calls `boxpp_generate_protocol()` on it. A file both trees have is a configure error (no
silent override). The ledger's spec files are configure dependencies, so a change to the ledger's
spec regenerates billing.

- What a protocol **imports** are models, enums and types, and the **clients** of the services it
  calls. It never gets their server code.
- The ledger's models are compiled into billing's `service_protocol_validators` like its own. They
  are the same wire format; they are different C++ types from the ledger's own build, which never
  meet (two processes).
- Generated models are in the global namespace, so provider models are named after their provider
  (`KvitumPaymentRequest`), and billing's own never reuse a ledger name.

Why not the alternatives:

| Alternative | Why not (yet) |
| --- | --- |
| Copy the ledger's specs into billing | Two `Funds`, drifting apart on the first change. |
| Move the shared models to a common spec package (`examples/common_spec/`) that both import | The right end state, but it changes the ledger's tree while its performance work is in flight (`feature/ledger-performance`). Section 7, step 2. |
| `IMPORTS` and `clients/` in boxpp's `boxpp_generate_protocol()` | The same thing, in boxpp. It is a change to boxpp's CMake contract, so it waits for the owner's yes; `cmake/BillingProtocol.cmake` is written so it can move there as is (section 7, step 1). |

## 4. Clients for third-party APIs: the provider's API as our spec

Every provider's HTTP API is written as a boxpp **service spec of the provider**
(`protocol/spec/clients/<Provider>Api.yaml`, one HTTP server `api`), with its request and response
bodies as models (`protocol/spec/models/psps/<provider>/`), its statuses and codes as enums
(`protocol/spec/enums/psps/`). boxpp's existing `cpp-client` generator turns it into
`<Provider>ApiApiClient`: one typed, `noexcept` method per provider operation, which writes the
request through the model's validator and validates the provider's answer into a model. A provider
that answers something we don't expect is a `ClientResult` error, never a half-read JSON.

```yaml
# protocol/spec/clients/KvitumApi.yaml
name: KvitumApi
type: service
resources:
  http: [api]                      # the provider's base URL comes from billing's settings
http/api/post/api/v1/payments:
  operationId: createPayment
  body: json::KvitumCreatePayment
  responses:
    200: json::KvitumPayment
```

Calling a provider is then a function call:

```cpp
const boxpp::ClientResult<KvitumPayment> answer = kvitum.createPayment(request);
```

What the providers do that a boxpp service doesn't, and where it goes:

| Provider habit | Where it lives |
| --- | --- |
| Authentication: a static key header, a bearer token, an HMAC of the body, a signature over chosen fields | **A signing `boxpp::HttpTransport`** per provider (`src/psps/<provider>/<Provider>Transport`), wrapping the shared `CurlTransport`: it sees the final URL and body and adds the headers. The generated client stays provider-agnostic. A signature that is a *field of the body* is computed by business code into the request's `Fields` before the call. |
| JSON keys that aren't C++ identifiers (`3ds`, `data-id`) | Not supported by the dialect: such a body is read by hand at the one place, marked `TODO(boxpp): wire names`. None of the 14 providers needed it, unless noted at the spec. |
| `application/x-www-form-urlencoded` or query-string bodies | The client generator writes JSON or protobuf only. A form operation is called through the transport directly from a function beside the client, marked `TODO(boxpp): form:: encoding`. |
| A 200 with an error inside (`{"status": "error"}`) | The response model has the error fields as `optional<…>`; business code checks them. |
| Errors with the provider's own body on 4xx/5xx | The generated client keeps only the status and boxpp's `Error.error`; the provider's text is lost. `TODO(boxpp): ClientResult keeps the raw body of an undeclared status.` |
| Webhooks signed over the **raw body**, or over every form field received (known or not) | **New in boxpp (this change): the `request` parameter kind.** `BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)` gives the handler the request as received, so the signature is checked over the exact bytes. Five lines in `HttpRouteMacros.hpp`; no generator or dialect change. The handler passes it to the service (`depositWebhook(psp, request)`), which hands it to the provider's integration (`PspIntegration::receiveDepositWebhook` / `receiveWithdrawalWebhook`), whose signature check runs before its webhook reads anything. |
| Webhooks as form posts (`x-www-form-urlencoded`) | boxpp's `multipart::` reads `key=value&…` without percent-decoding, so it can't validate them. The endpoint declares no body; the handler decodes the form the way the provider encodes it (each provider differs, see its notes) and validates the fields into the provider's model with boxpp's form reader (`psps/transport/FormModel`). `TODO(boxpp): form:: encoding` would make that generated. |

One transport (one `CurlTransport`, its connection pool) is shared by every client; each provider's
signing transport wraps it.

## 5. billing_service itself

```
examples/billing_service/
  protocol/spec/
    service/BillingService.yaml   http public|admin|callbacks, postgres billing, rabbitmq events, chron
    models/{requests,storage,core,psps/<p>}/   enums/   types/
    clients/<Provider>Api.yaml    one per provider
  src/
    service/BillingService.hpp, service/<Operation>.cpp
                                  the service class over the generated BillingServiceBase: the one
                                  entry point to the business logic, owner of everything below
    Http*.cpp, Chron*.cpp         one handler per endpoint (boxpp's rule): `BillingService& service`,
                                  one method call, Result::of
    billing/                      what the service holds and calls: deposits, withdrawals, state
                                  machine, fees (taking BillingService& for what they need)
    psps/<provider>/ one folder per provider: its PspId implementation,
                                  its transport, its status mapping
    billing/ledger/               the ledger: the postings billing owes (LedgerRequests, at least
                                  once), the verdict on its 207s; its balances are read through its
                                  generated client (logic/money/AvailableBalance picks the one)
    storage/              the storage: BillingStorage (every read) + BillingTx (a transaction),
                                  the only door to the data, returning …Data models
  db/billing/migrations/          dbmate; schema.sql snapshot → sqlpp11 tables at build time
  docs/source-notes/              the old code, described provider by provider (the port's source)
```

- **Storage**: PostgreSQL `billing` (one driver per database; today's tables are MySQL and are
  ported to PostgreSQL). The storage layer is one class, `BillingStorage`, whose members are every
  read billing does, plus its transaction, `BillingTx` (`storage().write(...)`: the locks, the
  appends, the at-least-once calls, the reads that must see the transaction), the ledger's way
  (`StorageReader` + `begin()` → `StorageTx`). It is written by AI and performance-tested, the only
  door to the data: it takes and returns only the generated models of the spec (`…Data`, the
  requests), strong types and enums, and business code never sees SQL, a table or a row.
- **One payment, one billing transaction, one ledger posting.** A state change and the ledger
  posting it causes can't share a database transaction any more (two services). So a state change
  makes the posting **at least once** (boxpp's outbox, ../../docs/proposals/OUTBOX.md): written in
  `boxpp_outbox` in the same billing transaction, delivered by boxpp right after the commit and retried
  by its own job until the ledger takes it (Posted, AlreadyPosted, NothingToPost) or refuses it (a
  withdrawal's refused hold closes the withdrawal: `onRefused`). The ledger's idempotency key
  (`{transaction_id}:{operation}`) makes a repeat harmless. Today's code books the balance in
  the same MySQL transaction as the state change; this is the one deliberate change of behaviour,
  forced by the split, and it is what keeps it safe.
- **A provider is an implementation of one interface** (`psps/PspId.hpp`),
  the same shape as today's `IPsp`, chosen by the `PspId` enum (the ledger's,
  same numbers as today's `engine::api::PaymentProvider`).

## 6. What stays behind, and how billing reaches it

| Today's dependency (in account_service) | In billing |
| --- | --- |
| Balances (`BalanceController`, `FundsTransaction`) | The ledger, through its client (COMPATIBILITY.md maps every reason). |
| Deposit promo / bonuses on approval | An event (`DepositApproved` on `rabbitmq/events`), consumed by account_service. `TODO(billing)` where today's code calls it inline and uses the answer. |
| Notifications (push "deposit approved", unfinished-deposit reminder) | Events, same. |
| Player data (country, KYC level, limits, test flag) | account_service's generated client (`getAccountService()`: `getBillingProfile`, a `json::optional`, read with `OR_404`; `checkLimits`), marked `TODO(account_service)`: the endpoints don't exist yet. |
| Exchange rates | Billing's own table (`exchange_rate`), as today's (`currencies_exchange`). |

## 7. Steps after this port

1. Move `cmake/BillingProtocol.cmake`'s two features into boxpp (`IMPORTS`, `clients/`), with the
   generator tests the codegen rules ask for.
2. A common spec package for money (`Funds`, `MoneyConfig`, `Currency`, `MoneyType`, the cents
   types, `PspId`, `PlayerId`) imported by the ledger, billing and casino alike.
3. boxpp features the providers need: raw request body for webhook signatures, `form::` bodies in
   the server and the client, raw body in a client error.
4. Go through the `TODO(billing):` list (`grep -rn "TODO(billing)" examples/billing_service`).

## Decisions to review

Listed in `HANDOVER.md` with the alternative that was not taken.
