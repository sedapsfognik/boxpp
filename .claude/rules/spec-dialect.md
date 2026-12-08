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

- **Strong types never convert.** A `NoteId` is not an `id`, a `TableId` or a
  `uint64_t`: no implicit or explicit conversion in either direction.
  Behaviour goes in free functions, never in a hand-written class (`cpp.class`
  is rejected).
- **Derivation only narrows.** Derived types and models may tighten limits and
  patterns, never widen them. The only way back to a parent model is
  `XxxValidator::toParent(model)`.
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
  Models are written only as media-type keys (see HTTP below).
- **A GET or DELETE has no body.** HTTP gives a GET body no meaning: browsers
  can't send one and proxies drop it. Their input is the path and a `query:`
  model; a read that needs a structured body is a POST.

## Spec kinds (root `type:`)

| `type:` | Is | Read by |
| --- | --- | --- |
| `object` | a model with `properties:` | `boxpp_codegen/spec/models.py`, then `emit/models.py` and the other model emitters |
| another model's name | a derived model, flattened before generation | `boxpp_codegen/spec/models.py` |
| a primitive or a type name, no `properties:` (in `spec/types/`) | a derived type | `boxpp_codegen/spec/types.py`, `emit/types.py` |
| `string_enum` / `integer_enum` | an enum | `boxpp_codegen/spec/enums.py` (its docstring has the grammar) |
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
  - `array<T>`, which nests with `optional<…>`
- Constraints: `minimum`, `maximum`, `minLength`, `maxLength`, `pattern`, and for
  integers `except: [..]` (values the range allows but the field doesn't, e.g.
  `except: [0]`; each must lie in the range). Patterns use Boost.Regex.
- Generated: `<Model>.hpp`, an immutable class with const getters and a private
  constructor, plus `<Model>Validator.hpp`, the only way to build one
  (`create(...)` → `CreateResult`, `write<T>()` → `WriteResult`). A model instance
  is valid by construction.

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
    `value()`, comparisons and `std::hash`, and no conversions.
  - **representation**: `cpp.type`, `cpp.from`, `cpp.to`, `cpp.include` map it
    to an existing C++ type (`std::chrono::…`). It must derive from a primitive.

## Derived models and families (`boxpp_codegen/spec/models.py`)

- `type: <ParentModel>` inherits every field. Parent fields come first, then the
  child's own. The spec may omit `properties:`.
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
  in `src/<EndpointHeaderName>.cpp`.
- HTTP header models live in `models/http_headers/<Header-Name>.yaml`, as a type
  (`X-Request-Id: type: uuid`).

## Service specs

A service spec has `name:`, `type: service`, `resources:` and then one key per
endpoint. `operationId:` is optional (a name is derived from the key); `summary:`
and `description:` are documentation.

```yaml
resources:            # every kind is a list of names; each name needs a settings entry
  http: [public, admin]
  postgres: [notes]
  mysql: [audit]
  redis: [cache]
  rabbitmq: [bus]
  websocket: [public, admin]
  tgbot: [main, support]
```

### HTTP: `http/<server>/<method>/<path>`

- `<method>` is one of get, post, put, delete, patch. Path parameters are written
  `{name}`. A server can't be named like a method.
- `parameters:` list, each entry one of:
  - `- application/json: <Model>` or `- application/x-protobuf: <Model>`: the body
  - `- application/json: array<Model>`: a list body (JSON only, no headers or
    multipart beside it); the handler takes it as `items`,
    `BOXPP_HTTP(Service, Model, items)`, a `std::vector<std::shared_ptr<Model>>`.
    An element that isn't a valid Model fails the request (400, with its index)
  - `- query: <Model>`: the query string **and** the `{name}` path parameters,
    which must be fields of this model
  - `- header: <Header-Name>`: required (`required: false` relaxes it)
  - `- multipart/form-data: <Model>`

  GET and DELETE take no body (no `application/…` or `multipart/form-data` parameter).
- `responses:` has `"200": {application/json: <Model>}` (or
  `application/x-protobuf:`), or `array<Model>` for a JSON list (the handler
  returns `HttpResult<std::vector<Model>>`). Other codes may have only a
  `description:`.
- `authorization: {type: jwt | api_key}`. Leave it out for a public endpoint.
- **Rejected with an error:**
  - `schema:` / `$ref:` / `type:` in a response
  - `body:` / `in:` / `schema:` parameters
  - `consumes:` / `produces:`
  - `paths:` and `operations:` blocks
  - the old `http/<method>/<path>` key
  - a body on a GET or DELETE

### WebSocket: `ws/<server>/<Model>`

- Clients connect to `ws://host:port/<server>`.
- One server takes one family whose field is an integer `type_id` (u32, 1 or
  more). `<Model>` is a member.
- `parameters: [application/json: <Model>]`, and `response: {application/json: <Reply>}`.
- The envelope is `{"type_id": n, "id": <optional integer, echoed>, "data": {…}}`.
  The reply carries the same `type_id` and `id`, with `data` or `error: {code, message}`.

### Telegram: `tgbot/<bot>/<Model>` and `tgbot/<bot>/text`

- One bot takes one family whose field is a string `command`, with pattern
  `^[a-z0-9_]{1,32}$`. Each member's `const:` is the text after the `/`.
- The member model's `description:` (at most 256 characters) is the bot's menu
  text, published on start.
- `parameters: [application/sss: <Model>]`: arguments are space-separated, and the
  last free-text string field takes the rest of the line.
- `tgbot/<bot>/text` handles plain text, parsed into its model the same way.

### RabbitMQ: `rmq/<connection>/<queue>` and `rmq/<connection>/<queue>/<Model>`

- The queue key declares and binds the queue: `bindings: [{exchange, routingKey}]`,
  with wildcards allowed. Each `…/<Model>` key is a message the queue takes, with
  the body being the model's JSON.
- A queue taking several messages takes one family. The discriminator is any
  integer or string field, read from the body. A queue with one message may take
  any model.
- `response: {exchange, routingKey, application/json: <Model>}` publishes the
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
