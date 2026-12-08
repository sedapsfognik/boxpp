> **Parked draft, outdated: not the contract.** A draft of a future README, written before the
> rename-only migration was agreed. It contradicts decisions made since (handler macros stay,
> arrays use minLength/maxLength, WebSocket clients between services), and the code, `README.md`
> and `.claude/rules/` win wherever they disagree. Ideas from it become real one at a time, each
> with its own design approved by the owner. Still open from the migration's follow-ups:
> service-to-service clients (async `.then()` / `.get()`, WebSocket clients between services,
> handler macros for messages a service pushes, a generated `clients` settings section) and spec
> format changes, agreed one at a time. Done since: the `tools/boxpp` command.

# boxpp

**Describe your services in YAML. Write only the business logic. boxpp generates the rest.**

boxpp is a C++20 framework for building backend services from a single protocol
specification. You describe your data models and endpoints once: HTTP, WebSocket,
RabbitMQ, scheduled jobs and Telegram bots all come from the same spec. boxpp then
generates validated model classes, the service skeleton, routing, serialization,
authorization, configuration loading and typed clients for C++, TypeScript and QML.

What is left for you is one `.cpp` file per endpoint, and each one contains only
business logic.

```cpp
// services/orders/handlers/HttpPostOrders.cpp  (the only kind of file you write)
#include "orders/OrdersService.hpp"

namespace shop
{

boxpp::HttpResult<Order> OrdersService::httpPostOrders(const HttpPostOrdersRequest& req)
{
  if (req.body.items().empty())
    return boxpp::http::badRequest("an order needs at least one item");

  auto id = mysql().insert(OrderRow::from(req.body, req.auth.subject()));
  return Order::make(id, req.body.items(), OrderStatus::Pending);
}

} // namespace shop
```

By the time this function runs, the request was parsed, validated against the
spec and authorized, so `req.body` is a valid `CreateOrderRequest`. The returned
`Order` is validated, serialized as JSON and sent with status 200. A malformed
request never reaches your code, and an invalid response never leaves the service.

---

## Contents

- [Why boxpp](#why-boxpp)
- [Quick start](#quick-start)
- [Project layout](#project-layout)
- [The protocol](#the-protocol)
  - [Manifest](#manifest-boxppyaml)
  - [Models](#models)
  - [Enums](#enums)
  - [External types](#external-types)
  - [Services and endpoints](#services-and-endpoints)
  - [Service settings](#service-settings)
- [Writing handlers](#writing-handlers)
- [The `boxpp` command](#the-boxpp-command)
- [Building](#building)
- [Configuration and running](#configuration-and-running)
- [Generated clients](#generated-clients)
- [Testing](#testing)
- [Evolving the protocol](#evolving-the-protocol)
- [Working with AI agents and code review](#working-with-ai-agents-and-code-review)
- [Guarantees](#guarantees)
- [Requirements](#requirements)
- [License](#license)

---

## Why boxpp

| You write | boxpp generates |
| --- | --- |
| Models in YAML: fields, types, constraints | Immutable C++ model classes with validators, readers and writers for JSON, Protobuf, URL parameters, headers, form data, Redis hashes and SQL rows |
| Endpoints in YAML: HTTP, WebSocket, RabbitMQ, scheduled jobs, Telegram bot | The service class, routing, request parsing and validation, authorization, response serialization, logging and timing of every call |
| Settings sections your service needs | A typed `Settings` model, validated at startup, and a sample config file |
| One `.cpp` per endpoint with the business logic | `main()`, the build target, typed clients for C++, TypeScript and QML, and a Dockerfile with a local compose stack |

What you never write: getters and setters, constructors, validation code,
serialization code, routing code, `main()`, or hand-rolled HTTP calls between
services.

What you always get:

- **Always valid.** If a model object exists, it passed validation. There is no
  way to construct an invalid one.
- **No exceptions.** The model and validation layer is `noexcept`. Errors come
  back as values, with the exact field path and the reason.
- **One contract for both sides.** Services and their clients are generated from
  the same spec, so they can't disagree on types or rules.

---

## Quick start

The example builds a small `shop` project with one `orders` service.

### 1. Add boxpp to your repository

```bash
git submodule add https://github.com/sedapsfognik/boxpp.git boxpp
git submodule update --init --recursive
```

boxpp lives in your repository as a submodule. The `boxpp` command is at
`./boxpp/bin/boxpp`; the examples below assume you added it to your `PATH` or
created an alias:

```bash
alias boxpp=./boxpp/bin/boxpp
```

### 2. Create the project

```bash
boxpp init shop
```

This writes the project skeleton next to the submodule: `boxpp.yaml`,
`CMakeLists.txt`, `conanfile.txt`, `.gitignore`, `AGENTS.md` and an empty
`protocol/` folder. See [Project layout](#project-layout).

### 3. Describe a model and a service

```bash
boxpp new service orders
```

This creates `protocol/services/orders/OrdersService.yaml`. Describe what the
service accepts and returns:

```yaml
# protocol/models/CreateOrderRequest.yaml
name: CreateOrderRequest
type: object
properties:
  items:
    type: array<OrderItem>
    minItems: 1
  comment:
    type: optional<string>
    maxLength: 500
```

```yaml
# protocol/services/orders/OrdersService.yaml
boxpp: 1
name: OrdersService

http/post/orders:
  summary: Create an order
  body: CreateOrderRequest
  responses:
    200: Order
  auth: jwt
```

### 4. Generate

```bash
boxpp generate
```

This generates everything into `build/boxpp/` (never committed) and creates one
handler stub for each endpoint that doesn't have one yet:

```text
created  services/orders/handlers/HttpPostOrders.cpp   ← implement this
created  services/orders/Lifecycle.cpp                  ← optional startup/shutdown hooks
```

A stub compiles but answers `501 Not Implemented` until you fill it in.

### 5. Write the business logic

Open `services/orders/handlers/HttpPostOrders.cpp` and replace the body. That's
the only step that needs a human or an AI agent.

### 6. Build and run

```bash
boxpp deps            # installs only the dependencies your protocol actually uses
boxpp build
boxpp config orders > config/orders.json   # sample config, edit the values
./build/bin/orders config/orders.json
```

```bash
curl -X POST localhost:8080/orders \
  -H "Authorization: Bearer $TOKEN" \
  -d '{"items":[{"sku":"A-1","quantity":2}]}'
```

`boxpp up orders` does the same in Docker, together with every piece of
infrastructure the service uses (MySQL, Redis, RabbitMQ).

---

## Project layout

```text
shop/
├── boxpp/                       # the framework (git submodule), never edited
├── boxpp.yaml                   # project manifest
├── protocol/                    # THE CONTRACT: hand-written YAML, reviewed carefully
│   ├── models/
│   │   ├── CreateOrderRequest.yaml
│   │   ├── Order.yaml
│   │   └── OrderItem.yaml
│   ├── enums/
│   │   └── OrderStatus.yaml
│   ├── external/                # your own C++ types used inside models
│   ├── headers/                 # header models, e.g. X-Request-Id.yaml
│   └── services/
│       └── orders/
│           ├── OrdersService.yaml
│           └── OrdersSettings.yaml   # settings only this service needs (optional)
├── services/
│   └── orders/                  # THE BUSINESS LOGIC: hand-written C++
│       ├── handlers/            # one .cpp per endpoint
│       │   └── HttpPostOrders.cpp
│       ├── lib/                 # your own helpers shared by the handlers (optional)
│       └── Lifecycle.cpp        # onInit / onShutdown (optional)
├── tests/                       # your tests
├── config/                      # runtime config per service (JSON)
├── CMakeLists.txt
├── conanfile.txt
└── build/                       # everything generated or compiled, git-ignored
    └── boxpp/
        ├── cpp/                 # models, enums, settings, service classes, main()
        ├── clients/             # C++ / TypeScript / QML clients
        └── docker/
```

Two folders hold everything a human writes: `protocol/` (what the services
promise) and `services/*/handlers/` (how they keep the promise). Everything else
is the framework, generated, or build output.

The protocol can also be a repository of its own, added as a second submodule.
That's the right choice when several repositories (services, a web app, a mobile
app) must share one contract. Point the manifest at it:

```yaml
protocol: shared/protocol     # a submodule shared with the web and mobile apps
```

---

## The protocol

### Manifest (`boxpp.yaml`)

```yaml
boxpp: 1
project: shop
namespace: shop                # C++ namespace of the generated code

protocol: protocol             # where the YAML lives
services: services             # where each service's handlers live

clients:                       # optional: which clients to generate, and where
  cpp:        build/boxpp/clients/cpp
  typescript: web/src/api
  qml:        app/qml/api
```

Services are discovered from `protocol/services/*/`, so adding a service never
touches the manifest.

### Models

A model is an object with typed, constrained properties. The spec is the single
source of truth; the C++ class, its validator and every reader and writer come
from it.

```yaml
# protocol/models/Order.yaml
name: Order
type: object
description: An order as returned to clients
properties:
  id:
    type: i64
    minimum: 1
  items:
    type: array<OrderItem>
    minItems: 1
  status:
    type: OrderStatus           # an enum
  createdAt:
    type: Timestamp             # an external type
  comment:
    type: optional<string>
    maxLength: 500
```

| Type | Notes |
| --- | --- |
| `i8` … `i64`, `u8` … `u64` | range-checked against the type's limits and `minimum` / `maximum` |
| `f32`, `f64` | `minimum` / `maximum` |
| `bool` | |
| `string` | `minLength`, `maxLength`, `pattern` (regex) |
| `uuid`, `email`, `url`, `json` | format-checked |
| `array<T>` | `minItems`, `maxItems`, `uniqueItems` |
| `optional<T>` | may be absent; add `nullable: true` to also accept `null` |
| a model name | nested object, validated recursively |
| an enum name | must be one of the enum's values |
| an external type | your own C++ type (see below) |

In C++, a model is immutable and can only come out of validation:

```cpp
auto [order, error] = Order::read<boxpp::JsonReader>(json);   // parse + validate
if (error)
  log().warn("bad order: {}", *error);   // e.g. "items[2].quantity: 0 is below minimum 1"

auto made = Order::make(id, items, OrderStatus::Pending);    // build + validate
std::string out = made->write<boxpp::JsonWriter>();
```

Every model has `Ptr` and `CPtr` aliases (`std::shared_ptr<Order>` and
`std::shared_ptr<const Order>`).

### Enums

```yaml
# protocol/enums/OrderStatus.yaml
name: OrderStatus
type: string                    # or: integer
values: [Pending, Paid, Shipped, Cancelled]
```

### External types

Use your own C++ type inside models when the built-in types aren't enough:

```yaml
# protocol/external/Timestamp.yaml
name: Timestamp
cpp:
  type: std::chrono::system_clock::time_point
  include: <chrono>
  wire: i64                     # how it's carried on the wire
  convert: shop::timestampFromMillis / shop::timestampToMillis
```

### Services and endpoints

A service spec lists endpoints. The key says which transport and where; the
handler name is derived from the key (`http/post/orders` → `httpPostOrders`),
so you never repeat it in code. Set `handler:` to choose a different name.

```yaml
# protocol/services/orders/OrdersService.yaml
boxpp: 1
name: OrdersService
description: Creates and tracks orders

# --- HTTP -------------------------------------------------------------------
http/get/health:
  summary: Liveness probe
  responses:
    200: HealthResponse          # public: no `auth`

http/get/orders/{orderId}:
  summary: Get one order
  params: GetOrderParams         # path + query parameters, validated as one model
  headers: [X-Request-Id]
  responses:
    200: Order
    404: ErrorResponse
  auth: jwt                      # or: api_key

http/post/orders:
  summary: Create an order
  body: CreateOrderRequest       # JSON by default
  responses:
    200: Order
  auth: jwt

http/post/orders/import:
  body: ImportOrdersRequest
  format: protobuf               # body and response as application/x-protobuf
  responses:
    200: ImportOrdersResponse
  auth: api_key

# --- WebSocket ----------------------------------------------------------------
ws/orders.track:
  summary: Stream status changes of an order
  message: TrackOrderRequest     # what the client sends
  reply: OrderStatusChanged      # what the service sends back

# --- RabbitMQ -----------------------------------------------------------------
rmq/payments.completed:
  summary: Mark an order paid when the payment service reports success
  queue: orders.payments
  exchange: payments
  routingKey: payment.completed
  message: PaymentCompleted
  publish:                       # optional: a reply message
    exchange: orders
    routingKey: order.paid
    message: OrderPaid

# --- Scheduled jobs -----------------------------------------------------------
job/expire-unpaid:
  summary: Cancel orders unpaid for 24 hours
  every: 10m                     # or: cron: "0 3 * * *" (UTC)
  runOnStart: false

# --- Telegram bot -------------------------------------------------------------
tgbot/command/status:
  summary: /status <orderId> in chat
  args: OrderStatusCommand       # space-separated arguments, validated as a model
```

| Transport | Key | Inbound, validated before your handler | Outbound |
| --- | --- | --- | --- |
| HTTP | `http/<method>/<path>` | `body`, `params` (path + query), `headers`, auth | the response model and its status code |
| WebSocket | `ws/<path>` | `message` | `reply` on the same connection, or push later |
| RabbitMQ | `rmq/<name>` | `message` (invalid messages are rejected, not requeued) | optional `publish` |
| Scheduled job | `job/<name>` | — | — (never overlaps itself) |
| Telegram | `tgbot/command/<cmd>`, `tgbot/message/<Model>` | `args` / the message parsed as a model | messages via `tgbot()` |

A service uses only the transports it declares. A service with only HTTP
endpoints doesn't link RabbitMQ, WebSocket or Telegram code, and doesn't need
their settings.

### Service settings

Infrastructure settings (HTTP port and threads, JWT key, API key, MySQL, Redis,
RabbitMQ, WebSocket, Telegram, logs and crash dumps) are built in. Each section
is required only when the service uses that transport or storage.

Settings that only your service needs go into an optional settings spec next to
the service:

```yaml
# protocol/services/orders/OrdersSettings.yaml
name: OrdersSettings
type: object
properties:
  unpaidOrderTtlHours:
    type: u32
    minimum: 1
    maximum: 720
  paymentServiceUrl:
    type: url
```

They are validated at startup like any model, and available in handlers as
`settings().orders().unpaidOrderTtlHours()`.

Storage is declared in the service spec, so boxpp knows what to link, configure
and start in Docker:

```yaml
uses: [mysql, redis]
```

---

## Writing handlers

`boxpp generate` creates a stub for every new endpoint. The stub has the exact
signature, and you replace its body:

```cpp
// services/orders/handlers/HttpGetOrdersByOrderId.cpp
#include "orders/OrdersService.hpp"

namespace shop
{

boxpp::HttpResult<Order> OrdersService::httpGetOrdersByOrderId(const HttpGetOrdersByOrderIdRequest& req)
{
  auto row = mysql().findOrder(req.params.orderId());
  if (!row || row->ownerId() != req.auth.subject())
    return boxpp::http::notFound(ErrorResponse::make("order not found"));

  return Order::fromRow(*row);
}

} // namespace shop
```

Handler signatures are plain C++: no macros, so IDEs, debuggers and AI agents
can navigate them like any other function.

**What a handler receives.** One request object per endpoint, generated from the
spec, holding already-validated models:

| Field | Present when the spec has |
| --- | --- |
| `req.body` | `body:` (HTTP) |
| `req.params` | `params:` (path + query) |
| `req.headers` | `headers:` |
| `req.auth` | `auth: jwt` (claims: `subject()`, `expiresAt()`, custom claims) |
| `req.message` | `message:` (WebSocket, RabbitMQ) |
| `req.connection` | WebSocket: push more messages later, close |
| `req.args`, `req.chat` | Telegram |

**What a handler returns.** A result type matching the transport:

| Transport | Return type | Shortcuts |
| --- | --- | --- |
| HTTP | `boxpp::HttpResult<Model>` | return the model for 200; `boxpp::http::badRequest(...)`, `notFound(...)`, `conflict(...)`, `forbidden(...)`, `status(code, Model)` for the codes declared in the spec |
| WebSocket | `boxpp::WsResult<Model>` | return the reply model, or `boxpp::ws::noReply()` |
| RabbitMQ | `boxpp::RmqResult<Model>` | return the publish model, `boxpp::rmq::ack()`, or `boxpp::rmq::retry()` to requeue |
| Job | `boxpp::JobResult` | `boxpp::job::ok()`, `boxpp::job::failed("why")` |
| Telegram | `boxpp::TgResult` | `boxpp::tg::reply("text")` |

Returning a model that fails validation turns into an internal error: it's
logged with the exact field and reason, and the client gets a 500, not a broken
payload.

**What a handler can use.** The service class gives access to everything the
service declared:

| Accessor | What |
| --- | --- |
| `settings()` | the validated settings, read-only |
| `mysql()` | pooled MySQL connection (sqlpp11); read and write models directly from rows |
| `redis()` | Redis client; read and write models as hashes |
| `rmq()` | publish models to exchanges |
| `ws()` | push models to connected WebSocket clients |
| `tgbot()` | send Telegram messages |
| `log()` | logger tagged with the endpoint and request id |
| `clients()` | generated clients of other boxpp services in your protocol |

Every call is logged with its start, end, duration and result automatically, so
handlers don't log those themselves.

**Shared code.** Helpers used by several handlers go into
`services/<name>/lib/`. They're compiled into the service automatically.

**Lifecycle hooks.** `services/<name>/Lifecycle.cpp` is optional:

```cpp
bool OrdersService::onInit()      // runs once, after all transports and storage are up
{
  return mysql().ping();          // false aborts startup
}

void OrdersService::onShutdown()  // runs once, before anything is torn down
{
}
```

**Handlers that no longer match the spec.** If an endpoint is removed or renamed
in the spec, `boxpp generate` never deletes your file. It reports the handler as
orphaned, and the build fails until you move or delete it. You can't silently
lose code, and you can't ship dead code.

---

## The `boxpp` command

| Command | What it does |
| --- | --- |
| `boxpp init <project>` | Creates the project skeleton next to the submodule |
| `boxpp new service <name>` | Adds a service: spec skeleton, handlers folder, config entry |
| `boxpp new model <Name>` / `new enum <Name>` | Adds a model or enum spec from a template |
| `boxpp check` | Validates the whole protocol: unknown types, duplicate names, invalid constraints, routes that collide, handlers missing or orphaned |
| `boxpp generate` | Generates all code into `build/boxpp/` and creates stubs for new endpoints. Never overwrites a file you own. |
| `boxpp diff <git-ref>` | Compares the protocol with another version and lists breaking changes (see [Evolving the protocol](#evolving-the-protocol)) |
| `boxpp deps` | Installs the dependencies the protocol uses (via Conan) |
| `boxpp build [service]` | Generates, configures and builds |
| `boxpp test [service]` | Builds and runs your tests |
| `boxpp config <service>` | Prints a sample config with every required section |
| `boxpp clients` | Generates the clients listed in the manifest |
| `boxpp up [service]` | Builds Docker images and starts the services with their infrastructure (MySQL, Redis, RabbitMQ) |
| `boxpp docs` | Generates HTML API docs and an OpenAPI file for the HTTP endpoints |
| `boxpp doctor` | Checks the toolchain: compiler, CMake, Conan, Python |

`boxpp build` runs `boxpp generate` itself, and CMake also regenerates whenever
a spec changes, so in daily work you edit YAML, edit handlers, and build.

---

## Building

`boxpp init` writes a `CMakeLists.txt` like this, and it rarely needs changes:

```cmake
cmake_minimum_required(VERSION 3.21)
project(shop LANGUAGES CXX)

add_subdirectory(boxpp)
boxpp_project(MANIFEST boxpp.yaml)   # generates the protocol library: shop::protocol

boxpp_service(orders)                # one line per service → executable build/bin/orders
boxpp_service(billing)
```

`boxpp_service` collects `services/<name>/**/*.cpp`, links the generated code
and only the runtime modules the service uses, and generates `main()`. Add your
own libraries with the usual CMake:

```cmake
boxpp_service(orders LINK fmt::fmt my::pricing)
```

To use the generated models without a service (a CLI tool, another program),
link `shop::protocol`. To use a generated client, link `shop::clients`.

**Dependencies.** The core (models, validation, JSON) needs only a C++20
compiler and nlohmann_json. Everything else is pulled in per module, and only
when your protocol uses it:

| Module | Pulled in when the protocol has | Libraries |
| --- | --- | --- |
| `boxpp::core` | always | nlohmann_json |
| `boxpp::protobuf` | `format: protobuf` | protobuf |
| `boxpp::http` | `http/` endpoints | Pistache, OpenSSL |
| `boxpp::ws` | `ws/` endpoints | Boost.Beast |
| `boxpp::rmq` | `rmq/` endpoints | AMQP-CPP, libevent |
| `boxpp::mysql` | `uses: [mysql]` | sqlpp11, libmysqlclient |
| `boxpp::redis` | `uses: [redis]` | Redis client |
| `boxpp::tgbot` | `tgbot/` endpoints | libcurl |
| `boxpp::jobs` | `job/` endpoints | date |

`boxpp deps` reads the protocol and installs exactly this set through Conan.

---

## Configuration and running

A service reads one JSON file at startup and validates it against its settings
model. A missing database host or a malformed key stops the service with a
precise message, not at the first request.

```json
{
  "service": { "name": "orders", "logs": "./logs", "crashDumps": "./crashes" },
  "http":    { "port": 8080, "threads": 4, "jwtKey": "${JWT_KEY}" },
  "mysql":   { "host": "127.0.0.1", "port": 3306, "user": "orders",
               "password": "${MYSQL_PASSWORD}", "database": "shop", "pool": 10 },
  "orders":  { "unpaidOrderTtlHours": 24, "paymentServiceUrl": "http://billing:8080" }
}
```

- `${NAME}` is replaced from the environment, so secrets stay out of files.
- `boxpp config <service>` prints this file with every section the service needs.
- Every running service gets rotating logs, crash dumps with a backtrace, and a
  graceful shutdown on `SIGINT` / `SIGTERM`.

---

## Generated clients

Every service gets typed clients generated from the same spec, so callers can't
send something the service would reject.

```cpp
// C++: from another service or a tool
shop::OrdersServiceClient orders("http://orders:8080", token);
auto result = orders.httpPostOrders(CreateOrderRequest::make(items, std::nullopt));
if (result)
  log().info("created order {}", result->id());
```

```ts
// TypeScript: web front end
import { OrdersServiceClient } from "./api/OrdersServiceClient";
const order = await new OrdersServiceClient(baseUrl, token).httpPostOrders({ items });
```

QML clients and model factories are generated for Qt applications.

---

## Testing

**Handler tests** call a handler directly, with an in-memory request built from
models and the service's dependencies replaced:

```cpp
#include <boxpp/testing.hpp>

TEST(Orders, RejectsAnEmptyOrder)
{
  auto service = boxpp::testing::make<shop::OrdersService>("tests/config/orders.json");
  auto result  = service->httpPostOrders(boxpp::testing::request<shop::HttpPostOrdersRequest>(
    R"({"items": []})", boxpp::testing::jwt("user-1")));
  EXPECT_EQ(result.status(), 400);
}
```

**End-to-end tests** start the real binary and call it through the generated
client:

```cpp
boxpp::testing::ServiceProcess orders("build/bin/orders", "tests/config/orders.json");
ASSERT_TRUE(orders.waitForReady());          // polls the health endpoint
shop::OrdersServiceClient client(orders.url(), boxpp::testing::jwt("user-1"));
// ... real requests; the process is stopped when `orders` leaves scope
```

`boxpp test` builds and runs both kinds. `boxpp up` gives end-to-end tests their
MySQL, Redis and RabbitMQ.

---

## Evolving the protocol

The protocol is a contract with every client that was built against it, so
changes are checked, not trusted:

```bash
boxpp diff origin/main
```

```text
BREAKING  OrdersService  http/post/orders: body CreateOrderRequest.comment changed optional<string> → string
BREAKING  Order          field `total` removed
ok        Order          field `discount` added as optional<i64>
ok        OrdersService  http/get/orders added
```

- **Safe**: adding endpoints, adding optional fields, relaxing constraints,
  adding enum values that clients may ignore.
- **Breaking**: removing or renaming anything, making a field required,
  tightening constraints, changing a type.

For a breaking change, add the new version next to the old one (for example
`http/post/v2/orders` and a `CreateOrderRequestV2` model), move the clients, then
remove the old one. Run `boxpp diff` in CI so a breaking change can't be merged
by accident.

---

## Working with AI agents and code review

boxpp splits a change into two kinds of files, and each gets a different kind of
review:

| Changed files | What a reviewer checks |
| --- | --- |
| `protocol/**/*.yaml` | **The contract.** Names, types, constraints, auth, breaking changes. This is the design review, and it's short because the spec is short. |
| `services/*/handlers/*.cpp`, `services/*/lib/*` | **The business logic.** Each file is one endpoint, so a review reads one function with already-validated inputs. |
| anything else | Should be nothing. Generated code isn't committed, so it can't appear in a pull request. |

The workflow for a feature, the same for a developer and an AI agent:

1. Change the protocol: add or modify models and endpoints.
2. Run `boxpp check`, then `boxpp diff origin/main` for anything breaking.
3. Run `boxpp generate`. New endpoints get stubs; removed ones are reported.
4. Implement the stubs: business logic only.
5. Run `boxpp test`.
6. Open the pull request. Its diff is YAML plus handler bodies.

`boxpp init` writes an `AGENTS.md` (also read by Claude Code, Cursor and Codex)
with these rules for agents:

- Never edit anything under `boxpp/` or `build/`.
- Change behaviour through the protocol first, then regenerate.
- Never write parsing, validation, serialization, routing or `main()`: if you
  need it, the protocol is missing something.
- One endpoint, one handler file; shared code goes to `lib/`.
- Finish with `boxpp check`, `boxpp test` and `boxpp diff origin/main`, and
  report any breaking change.

A CI job with `boxpp check`, `boxpp diff <base>` and `boxpp test` enforces the
same rules for everyone.

---

## Guarantees

- A handler only runs with input that passed validation and authorization.
- A response that fails validation never leaves the service.
- Generated code is never edited and never committed; regenerating is always safe.
- `boxpp generate` never overwrites or deletes a file you wrote.
- A missing or orphaned handler fails the build.
- A service links only what its protocol uses.
- Clients and services built from the same protocol always agree.

---

## Requirements

- C++20 compiler: GCC 11+, Clang 14+, Apple Clang 15+
- CMake 3.21+
- Python 3.9+ (code generation)
- Conan 2 (dependencies)
- Docker (optional, for `boxpp up`)

Linux and macOS are supported.

---

## License

To be decided before the first public release.
