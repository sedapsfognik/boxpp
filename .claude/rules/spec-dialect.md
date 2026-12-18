---
paths:
  - "**/spec/**"
  - "tools/**"
  - "cmake/**"
  - "examples/**"
---

# The spec dialect

The YAML dialect is the public contract. Adding an optional key or a type is
safe; renaming or removing a key or changing a default breaks every consumer.
The worked example of everything below is `examples/demo_service/protocol/spec/`.

## Decided — the owner's decisions; don't propose otherwise

- **C++ spells a field in camelCase** (decided 2026-12-18): a model's getters, its `Fields` members and
  its `create(...)` parameters are the spec's field names in camelCase (`psp_id` → `pspId()`,
  `.pspId = …`; a header model's `x-request-id` → `xRequestId()`), with no `get` prefix. The wire keeps the
  spec's name: JSON keys, form fields, query parameters and error texts (`[psp_id] is required`).
- **Strong types never convert.** A `NoteId` is not an `id`, a `TableId` or a
  `uint64_t`: no implicit or explicit conversion in either direction.
  Behaviour goes in free functions, never in a hand-written class (`cpp.class`
  is rejected).
- **A number has its root primitive's arithmetic, and every result is that
  primitive** (decided 2026-12-12): `+ - * / %`, unary `+ -` and the comparisons
  (`<boxpp/types/StrongNumber.hpp>`). The way back to the strong type is
  `create()`, which validates. Operands are a primitive number or a strong type
  of the same line (ancestors and descendants, never siblings). Overflow behaves
  as the primitive's: the caller checks untrusted values.
- **A model a storage holds or returns ends in `Data`** (decided 2026-12-13): `AccountData`,
  `JournalEntryData`, `TransferData`, in `models/storage/`. A PostgreSQL row and a Redis value
  alike, so a reader tells stored data from triggers (requests, events) and answers at a glance.
  Never `Row`: not every storage is a table.
- **Derivation only narrows.** Derived types and models may tighten limits and
  patterns, never widen them. The only way back to an ancestor model is
  `XxxValidator::to<Ancestor>(model)`, by value, for every ancestor.
- **Resources are declared by name and always required.** There is no optional
  resource and no `optional: true` flag. "Optional" in boxpp means only `optional<T>`.
- **One driver per database.** Don't offer "PostgreSQL or MySQL" variants of
  the same data.
- **The resource name is always written in the endpoint key**, even when only one
  of that kind is declared: `http/<server>/…`, `ws/<server>/…`, `tgbot/<bot>/…`,
  `rmq/<connection>/…`. A `server:`, `bot:` or `connection:` field is rejected.
- **Message types are model families.** The base declares the discriminator with
  `unique: override`, and every message sets it with `const:`. The value is unique
  per family, not per protocol. The ids live in the model spec, never in a
  handler.
- **Transport details never go in models.** Routing keys, exchanges, paths and
  queues belong to the service spec, because a model can be reused anywhere. The
  owner picks the family field's type (integer or string); don't force one.
- **WebSocket:** no channel key, and the envelope's `id` is a non-negative integer.
- **HTTP:** no message families (method and path already tell endpoints apart),
  and no `/public` or `/private` path prefixes (each server has its own port).
- **Inputs are keys, payloads name their encoding** (decided 2026-12-08): an HTTP
  endpoint has `headers:`, `query:` and `body: <encoding>::<Model>` (`json::`,
  `protobuf::`, `multipart::`; `json::array<Model>` for a list), each at most
  once; there is no `parameters:` list. A message key (`ws/`, `rmq/`, a
  `tgbot/` command) names its model in the key and has no `body:`; plain text
  is `body: sss::<Model>`. An HTTP response is `<status>: <encoding>::<Model>`, a
  WebSocket reply `response: json::<Model>`, a RabbitMQ publish
  `response: {exchange, routingKey, body: json::<Model>}`: no media-type keys anywhere.
- **Every HTTP status is declared or boxpp's** (decided 2026-12-08): the
  handler answers only the statuses its spec declares (a generated `Result`),
  boxpp only 400, 401, 500 and 404 for no route, every error as a JSON `Error`.
- **Every failure answers its own status, one per cause** (decided 2026-12-18,
  docs/proposals/ERROR_MACROS.md 12–17), the same for every caller, a browser or another service:

  | Cause | Status |
  | --- | --- |
  | The request fails validation, or breaks a rule of the operation | 400 |
  | The `auth:` credential is missing or wrong | 401 |
  | A command names a record that isn't there, or the path matches no route | 404 |
  | A valid request the current state refuses | 409 |
  | What we didn't expect: an exception, a broken invariant, a record our own data points at that isn't there, another of our services refusing our call | 500 |
  | A service we depend on failed (5xx, no answer) | 502 |
  | Our storage failed | 503 |

  The status is written where the failure is decided (`OR_<status>`, a builder): no helper folds one
  kind into another (billing's `as400Or503` and the others were removed for that). An endpoint declares
  the error statuses it answers; a service whose operations answer them all declares them once, in a root
  `responses:` block.
- **A read answers `null`; a command on a missing record answers 404** (decided 2026-12-18):
  - **A read** only gives back what is stored: a record by its id, a lookup, a list. "Nothing" is an
    answer, not a failure: `200: json::optional<Model>` with `null` (a list answers `[]`). The caller
    decides whether nothing is an error, with `TRY` or `OR_<status>`, exactly as it does for its own
    storage's `std::optional`. A read never answers 404 for a record it didn't find.
  - **A command** does something to a record the request names (approve deposit 7, cancel withdrawal 9,
    set a payment's receipt, start a deposit for player 12). Nothing can't be its answer: the record the
    request named isn't there, so it answers 404 (`OR_404` in its operation).
  - **A record our own data points at** (a payment's player, the row the operation just wrote, the
    original row of a withdrawal) that isn't there is our bug, not the caller's: 500 (`OR_500`), so a
    provider retries a webhook instead of giving up.
  - So between our services a 404 always means the caller got something wrong (a command on a record
    that isn't there, or a path nothing answers), and the caller's `TRY` answers it as 500.
- **A GET or DELETE has no body.** HTTP gives a GET body no meaning: browsers
  can't send one and proxies drop it. Their input is the path and a `query:`
  model; a read that needs a structured body is a POST.
- **Auth is `auth: <credential>(<place>)`, long forms only** (decided 2026-12-15): `key` or `jwt`,
  in `header <name>`, `query <name>` or `bearer`. No short forms (`api_key`, `jwt`), no
  `authorization:` key, no `basic` (not now). Each endpoint states its own `auth:`; without one it is
  public. No service-wide default (a root `auth:` is refused) and no `auth: none`.
- **At least once is a way to call, not a service feature** (decided 2026-12-15, docs/proposals/OUTBOX.md):
  no outbox keys in a spec; every generated client has its at-least-once form, and an endpoint that
  mustn't get a call twice says `idempotent: false`. The retry job's settings are an
  `outbox: OutboxSettings` field of the service's settings model; a call never gives up on its own (only
  a refusal stops it); the first delivery runs on the request's thread, right after the commit.
- **A service is `src/service/`, `src/triggers/`, `src/storage/` and `src/logic/`, and an operation is
  one file** (decided 2026-12-17): `src/service/<Operation>.cpp` holds the method its trigger calls (the
  shell: storage, other services) and that operation's pure functions, `static` members of the service
  declared in its one header, taking and returning values only, unit-tested directly. Never a free
  function that takes the service (`service-runtime.md`, "Shape").
- **Header names are lowercase, everywhere** (decided 2026-12-15): the spec's `headers:` and
  `auth:`, `models/http_headers/<name>.yaml`, the generated clients, every lookup in code. An
  uppercase letter in a spec header is refused with the lowercase form.

## Spec kinds (root `type:`)

| `type:` | Is | Read by |
| --- | --- | --- |
| `object` | a model with `properties:` | `boxpp_codegen/spec/models.py`, then `emit/models.py` and the other model emitters |
| another model's name | a derived model, flattened before generation | `boxpp_codegen/spec/models.py` |
| a primitive or a type name, no `properties:` (in `spec/types/`) | a derived type | `boxpp_codegen/spec/types.py`, `emit/types.py` |
| `string_enum` / `integer_enum` | an enum; a `string_enum` whose wire strings aren't PascalCase maps each name to its string (`values: {AsyncFormResponse: "async-form-response"}`), never lists the names and then aliases them; the string is the value's only spelling (written and read), the name only C++; no `Invalid` value for "didn't parse" (`fromString` answers `std::nullopt`) | `boxpp_codegen/spec/enums.py` (its docstring has the grammar) |
| `external` | legacy spelling of a derived type with a C++ representation | `boxpp_codegen/spec/external.py` |
| `service` | a service | `boxpp_codegen/spec/service.py`, read by the service, header and client emitters |

## Models

- A field with only a type may be written short: `funds: FundsChange` is
  `funds: {type: FundsChange}`. A field with constraints keeps the mapping
  (`type:` plus `minimum:`, `pattern:`, …). The loader turns the short form into
  the long one (`load_spec`), so generators never see it. A short field is
  documented with a YAML `# comment`, which no generator carries over (a field's
  `description:` only reaches the TypeScript client). The ledger's models use the
  short form throughout; model-level `description:` stays (a bot uses it as menu
  text).
- Fields go under `properties:` and are **required by default**. `optional<T>` means
  the field may be absent. `nullable: true` means it may be JSON `null`; the two
  are separate.
- Field types:
  - `i8`…`i64`, `u8`…`u64`, `f32`, `f64`, `bool`, `string`, `json`
  - a model or enum by PascalCase name
  - a derived type
  - `array<T>`, which nests with `optional<…>`; `array<SomeEnum>` is a `std::vector` of the enum,
    each element read and written like a scalar field of that enum (an `integer_enum` a number, a
    `string_enum` its name), an unknown one an error naming its index
- Constraints: `minimum`, `maximum`, `minLength`, `maxLength`, `pattern`, and for
  integers `except: [..]` (values the range allows but the field doesn't, e.g.
  `except: [0]`; each must lie in the range). Patterns use Boost.Regex.
- Generated: `<Model>.hpp` / `.cpp`, an immutable class with const getters and a
  constructor that takes a key (`ConstructKey`) only its validator can make,
  plus `<Model>Validator.hpp` / `.tpp` / `.cpp`, the only way to build one
  (`create(...)` → `CreateResult`, `read(reader)` from an open reader, `write<T>()` →
  `WriteResult`). A model instance is valid by construction.
- A model holds the models it nests **by value**: a required one is a plain member
  (`const Address& home()`, never null, so reading fails when it is missing), an optional or
  nullable one a `std::optional` (`const std::optional<Address>&`), an array a `std::vector`.
  So no model may contain itself, directly or through others (`A` → `B` → `optional<A>`):
  generation fails (`check_nesting`, `spec/models.py`); arrays don't count. Whole models still
  travel as `Ptr`/`CPtr` (`std::shared_ptr`), the way validators hand them out.
- `create(...)` and the constructor take every field in the flattened spec's order (a derived
  model: its parents' fields first, then its own).
- Every model has `struct M::Fields`: its fields in the same order, named as its getters (camelCase), with the
  model's member types. A required field has no default (a required strong type or model left out
  doesn't compile); an optional one is `std::nullopt`, an array empty. `create(M::Fields)`
  validates like `create(...)`, so business code names what it means
  (`create({.reasonId = …, .closeAfter = {hold}})`, C++20; member order in C++17), and
  `fields()` returns a copy of a model's values, to derive a changed one. A braced list always
  means `Fields`: a one-field model's `create(value)` is a template for that reason. So no field
  may be named `fields` (`spec/models.py` refuses it).
- Every model has `digest()`: 16 hex digits of FNV-1a 64 over its fields in the spec's order
  (`<boxpp/Fnv1a.hpp>`; a number as 8 bytes, a string or an array as its size then its contents, an
  optional as a presence flag, a nested model through its own `addTo(hash)`). The same values give
  the same digest on every machine and build while the spec stays the same, so it can go in a
  stored key; a spec change to the model changes it.
- Every model has `toJson()`: compact JSON text, what its validator writes through the JSON adapter
  the build compiles (`boxpp::writeJsonText`; nlohmann orders the keys by name, RapidJSON keeps the
  spec's order; invalid UTF-8 is replaced, never thrown). For words people read; a stored key takes
  `digest()`. A valid model always writes, so a failure is a programming error (`boxpp::fatal`).
- Every model has `==`, `!=` and `<`, lexicographic over its fields in the spec's order
  (`std::tie`), so it can key a `std::map`. Every field type compares: a `json` field is its text,
  and an `f32`/`f64` is never NaN (`DoubleFieldValidator` refuses it).

## Derived types (`spec/types/`)

- `type:` names the parent, and the chain ends at a primitive, which is the wire
  type. Constraints are inherited and may only narrow; patterns and `except`
  values accumulate.
- boxpp ships `uuid`, `base64`, `timestamp` (ms since the epoch) and `ms`
  (a duration) in the root `spec/types/`. A project's `spec/types/` is found by
  walking up to 3 levels from the spec. All types share one namespace: a
  duplicate, a primitive's name or a cycle fails generation.
- Each type is one of two kinds:
  - **strong** (the default): a generated class with `create()` → `ValueResult`,
    `value()`, `toString()` (the value as text: a number in decimal, a bool as true or false, a
    string as it is), comparisons and `std::hash` (`<Type>Hash.hpp`), and no conversions. A number also
    derives from `boxpp::StrongNumber` and lists its `lineage` (itself and its
    strong ancestors), which gives it its root's arithmetic.
  - **representation**: `cpp.type`, `cpp.from`, `cpp.to`, `cpp.include` map it
    to an existing C++ type (`std::chrono::…`). It must derive from a primitive.

## Derived models and families (`boxpp_codegen/spec/models.py`)

- `type: <ParentModel>` inherits every field. Parent fields come first, then the
  child's own. The spec may omit `properties:`.
- A derived model's validator has `static Ancestor toAncestor(const Model&) noexcept` for every
  ancestor up the chain (parent, grandparent, …, the root model): the ancestor by value, built
  through the ancestor's validator from the model's values for its fields. A valid model is a
  valid ancestor, so a failure is a programming error (`boxpp::fatal`).
- Protobuf field numbers: the root model's fields get 1…99, and each derivation
  level starts at `level*100+1`. `protoNumber:` pins a number.
- `const: <value>` fixes a required integer or string field, within the field's
  constraints. It becomes `static constexpr kField` plus a static getter
  (`std::string_view` for strings). Reading accepts the field absent or equal;
  writing always writes it. A child can't change an inherited const.
- `unique: override` on a field the model declares itself (integer or string,
  without `const:`) makes the model a **family base**. Each member sets that field
  with `const:`. A child can't re-declare `unique`. `spec/service.py` `message_types()`
  checks membership and per-family uniqueness.

## A consumer's protocol

```
<service>/protocol/
  CMakeLists.txt      boxpp_generate_protocol(NAMESPACE <ns>)
  spec/{models,types,enums,service}/
  generated/cpp|js|qml/…   mirrors spec/, never committed
```

- Two service layouts are both current: `spec/service/<Name>.yaml` (flat) and
  `spec/service/<name>/<Name>.yaml` (nested, with service-local models and
  `*Settings.yaml` beside it). Don't convert one to the other as a drive-by.
- Hand-written C++ files are PascalCase (`HttpAdminGetNotes.cpp`). A handler lives
  in `src/triggers/<EndpointHeaderName>.cpp`; the service class the spec's `name: <Name>` leaves to the
  team (over the generated `<Name>Base`) in `src/service/<Name>.hpp`, with one `src/service/<Operation>.cpp`
  per operation (`service-runtime.md`, "Shape").
- HTTP header models live in `models/http_headers/<header-name>.yaml`, lowercase, named as the header
  (`x-request-id.yaml`: `name: x-request-id`, `type: uuid`). A file or `name:` with an uppercase letter
  is refused (`emit/service_headers.py`).

## Service specs

A service spec has `name:`, `type: service`, `resources:`, optionally `settings:`, and then one key
per endpoint. `operationId:` is optional (a name is derived from the key); `summary:`
and `description:` are documentation. A read's `operationId` starts with `get` (`handleGetPlayerBalances`,
a provider's `getPublicKey`), so the generated client's method is a getter like every function that
returns something (`cpp-code.md`, "Names").

**A service's settings are one model** (decided 2026-12-15). boxpp generates `<Name>SettingsBase` from
`resources:` (`spec/settings.py`, `boxpp service-settings`): `base: BaseSettings` and one required
field per declared resource, named `<name>_<kind>` after its accessor (`public_http: HttpSettings`,
`notes_postgres: DbSettings`, `bus_rmq: RmqSettings`, `public_ws: WsSettings`, `main_tg_bot:
TgBotSettings`, `cache_redis`, `audit_mysql`). `settings: <Model>` names the service's settings model,
a model of its protocol that derives from it (`type: <Name>SettingsBase`) and adds the service's own
fields; without the key the generated model is used. The settings JSON is that model, flat (resources
are keys, no `service` section), and settings models refuse a key they have no field for. A value the
service runs by (a timeout, a retry count, a batch size, where a service it calls is) belongs there, not
in a constant. `spec/service.py` `service_settings()` / `settings_model()` read the key; a `settings:`
model that doesn't derive from the generated one is refused. The generated model is read from the
service spec itself, `<Service>.yaml#settings`.

```yaml
resources:            # every kind is a list of names; each name is a required settings field
  http: [public, admin]
  postgres: [notes]
  mysql: [audit]
  redis: [cache]
  rabbitmq: [bus]
  websocket: [public, admin]
  tgbot: [main, support]
```

### The services a service calls: `ClientSettings` fields

A service calls another through that service's generated client (`boxpp cpp-client` from its spec,
`spec/clients/…/<Service>.yaml` or another service's own spec), built from its settings, nothing else.
The service's settings model names each service it calls as a field of boxpp's `ClientSettings`
(`service/settings/ClientSettings.yaml`: `base_url`, optional `api_key`, `timeout` in ms):

```yaml
# spec/models/settings/BillingSettings.yaml
properties:
  ledger_admin: ClientSettings
  account_service: ClientSettings
```

- Where the service is, its key and its timeout are settings, never spec keys. A missing field fails
  the settings' validation like any other, so the service never starts without it.
- The client puts `api_key` where the called spec's `auth:` says; nothing is sent without one.
- **A third party's API is `third_party: true`** at its spec's root (a payment provider's, an
  exchange-rate feed's; decided 2026-12-18, docs/proposals/ERROR_MACROS.md, 16–17). Its client answers
  `boxpp::ClientResult` / `ClientVoidResult`, and a request it refused to send is status 0. A spec
  without the key is a boxpp service's: its client answers `boxpp::ServiceClientResult` /
  `ServiceClientVoidResult`, which the result macros read by boxpp's contract between services (a 2xx
  is the value, `null` or `[]` no value, a 4xx 500, a 5xx or no answer 502;
  `service-runtime.md`, "Errors in one line"), and a request it refused to send is 400. Only `true`,
  or left out.
- **Between boxpp services a 404 is never "no value"** (decided 2026-12-18): no route and no record
  can't be told apart, and the router, the load balancer and the ingress answer 404 for a path they
  don't know. That is why a read answers `null` ("Decided": a read answers `null`, a command on a missing
  record 404).
- **Rejected:** `resources.clients` and `client/<name>` keys (gone, 2026-12-15), each with this form.

### HTTP: `http/<server>/<method>/<path>`

- `<method>` is one of get, post, put, delete, patch. Path parameters are written
  `{name}`. A server can't be named like a method.
- The inputs are keys of the endpoint, each at most once, in any combination:
  - `headers: [x-request-id, optional<x-trace-id>]`: header names, lowercase, each typed by
    `models/http_headers/<header-name>.yaml` (a string without one); `optional<…>`
    makes a header optional
  - `query: <Model>`: the query string **and** the `{name}` path parameters,
    which must be fields of this model
  - `body: <encoding>::<Model>`, the encoding one of `json::`, `protobuf::`,
    `multipart::` (multipart/form-data). `json::array<Model>` is a list body:
    the handler takes it as `items`, `BOXPP_HTTP(S, S& service, Model items)`, a
    `std::vector<std::shared_ptr<Model>>`, and an element that isn't a valid
    Model fails the request (400, with its index)

  ```yaml
  http/admin/post/deposit/approve:
    query: PlayerRef
    body: json::array<DepositApproved>
    responses:
      200: json::array<Receipt>
      404: json::Error           # no player with that id
    auth: key(header x-api-key)
  ```

  GET and DELETE take no `body:`.
- `responses:` declares every status the handler answers, each with its body:
  `<status>: <encoding>::<Model>` (`json::`, `protobuf::` for the 2xx;
  `json::array<Model>` for a list; `json::optional<Model>` for a 2xx that may have nothing to give,
  the model or `null`) or `<status>: none`. Exactly one 2xx; `207` (`multiStatus`) is
  for a list whose items carry their own status (a batch's receipts).
  `json::Error` is boxpp's error body (`{"error", "code"}`), for a 4xx or 5xx.
  boxpp answers 400 (an input fails validation), 401 (`auth:` fails) and
  500 (a handler that throws, or a result it can't send: a null, refused or unwritable model) by itself, as a JSON Error; a spec doesn't declare
  401 or 500 (400 only when the handler refuses on its own too). A root
  `responses:` block adds error statuses to every HTTP endpoint; an endpoint
  can't change one.
- The handler returns its endpoint's generated `Result`, one static
  constructor per declared status (`Result::ok(note)`,
  `Result::notFound("no note 7")`, `Result::noContent()`): a status or body the
  spec doesn't declare doesn't compile. `Result::of(result)` answers a `boxpp::ServiceResult` of the
  2xx's body (`ServiceResult<void>` for `none`): its error gets the status its type maps to only when
  declared here (`json::Error` or `none`), else boxpp's 500 (`service-runtime.md`, "Handlers").
- `auth: <credential>(<place>)`, on the endpoint (`spec/service.py` `parse_auth`):

  ```
  auth: key(header x-api-key)    the server's api_key setting, in the header x-api-key
  auth: key(query access_key)    the server's api_key setting, as the query parameter access_key
  auth: key(bearer)              the server's api_key setting, as authorization: Bearer <key> (RFC 6750)
  auth: jwt(bearer)              a JWT (HMAC-SHA512 with jwt_hs512key, exp), as authorization: Bearer <token>
  ```

  `<credential>` is `key` or `jwt`; `<place>` is `header <name>` (lowercase), `query <name>`
  (letters, digits, `_ . -`) or `bearer`. An endpoint without `auth:` is public; there is no
  service-wide default. The server reads the credential where it says (`HttpCredentials.hpp`) and
  answers 401 without it; the generated clients send the key or a token there.
- `idempotent: false` (`spec/service.py` `parse_idempotent`; default true): a call sent twice does twice
  what it does once, so the client's at-least-once method for it is `= delete`
  (`tx.atLeastOnce(client).<endpoint>(…)` doesn't compile). Only `true` or `false`, and only on an
  HTTP endpoint (a `ws/`, `rmq/`, `tgbot/` or `chron/` key with it is refused).
- **Rejected with an error:**
  - `schema:` / `$ref:` / `type:` in a response
  - `parameters:` (any endpoint kind): the inputs are `headers:` / `query:` / `body:`
  - a `body:` without its encoding (`body: Order`), or with one the place doesn't take
  - `authorization:` (root or endpoint), with the `auth:` to write; `auth: api_key` / `auth: jwt`,
    with their long forms (`key(header x-api-key)`, `jwt(bearer)`); `auth:` as a mapping; another
    credential (`basic(…)`) or place; `header`/`query` without a name, `bearer` with one; a header
    name with an uppercase letter (with the lowercase form); `auth: none`; `auth:` at the root (auth is
    set per endpoint)
  - a header in `headers:` with an uppercase letter, with the lowercase form
  - a response as a mapping (`"200": {application/json: …}`, `description:`), a
    declared 401 or 500, or no 2xx / two 2xx
  - `consumes:` / `produces:`
  - `paths:` and `operations:` blocks
  - the old `http/<method>/<path>` key
  - a body on a GET or DELETE
  - `idempotent:` that isn't true or false, or on a key that isn't `http/…`

### WebSocket: `ws/<server>/<Model>`

- Clients connect to `ws://host:port/<server>`.
- One server takes one family whose field is an integer `type_id` (u32, 1 or
  more). `<Model>` is a member.
- The message is the key's `<Model>` (no `body:`); the reply is `response: json::<Reply>`.
- The envelope is `{"type_id": n, "id": <optional integer, echoed>, "data": {…}}`.
  The reply carries the same `type_id` and `id`, with `data` or `error: {code, message}`.

### Telegram: `tgbot/<bot>/<Model>` and `tgbot/<bot>/text`

- One bot takes one family whose field is a string `command`, with pattern
  `^[a-z0-9_]{1,32}$`. Each member's `const:` is the text after the `/`.
- The member model's `description:` (at most 256 characters) is the bot's menu
  text, published on start.
- A command is the key's `<Model>` (no `body:`): arguments are space-separated, and
  the last free-text string field takes the rest of the line.
- `tgbot/<bot>/text` handles plain text, parsed the same way into `body: sss::<Model>`
  (without a `body:` the handler reads the raw text).

### RabbitMQ: `rmq/<connection>/<queue>` and `rmq/<connection>/<queue>/<Model>`

- The queue key declares and binds the queue: `bindings: [{exchange, routingKey}]`,
  with wildcards allowed. Each `…/<Model>` key is a message the queue takes, with
  the body being the model's JSON (no `body:`: the model is in the key).
- A queue taking several messages takes one family. The discriminator is any
  integer or string field, read from the body. A queue with one message may take
  any model.
- `response: {exchange, routingKey, body: json::<Model>}` publishes the
  handler's result. Add `connection: <name>` to publish on another connection.
  Without a `response:`, the handler returns `boxpp::RmqAck`.

### Chron: `chron/<job>`

- `schedule:` takes either `every: <N>ms|s|m|h|d` or `cron: "<5 fields, UTC>"`,
  plus `runOnStart: true|false`.
- A job never overlaps itself.

## Generated endpoint names

| Key | Header and handler file |
| --- | --- |
| `http/admin/get/notes/{public_id}` | `HttpAdminGetNotesPublicId` |
| `ws/public/GetNote` | `WsPublicGetNote` |
| `tgbot/main/Say` | `TgMainSay` |
| `rmq/bus/demo_commands/StoreNote` | `RmqDemoCommandsStoreNote` |
| `chron/demo_heartbeat` | `ChronDemoHeartbeat` |
