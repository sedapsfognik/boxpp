# Routing And Serialization

`HttpRoutes.hpp` is the largest and most intricate public header in the service
runtime. It is a header-only macro layer that turns terse endpoint declarations
into registered Pistache routes with validation, authorization, timing, and typed responses. Read
this before adding a macro variant or touching request/response handling.

## Public Macros (the only ones endpoint files should use)

```text
BOXPP_GET(ServiceType, "/path"[, type1, Model1[, type2, Model2]])
BOXPP_POST(ServiceType, "/path"[, type1, Model1[, ...[, type3, Model3]]])
BOXPP_GET_WITH_PATH(ServiceType, "/x/:id", headers, H, query, Q)
```

Everything else in the header — `BOXPP_GET_T0/T1/T2`, `BOXPP_POST_0..3`,
`BOXPP_POST_RAW_2`, `BOXPP_*_DISPATCH_*`, `BOXPP_DEFINE_ROUTE_TYPES`,
`BOXPP_BIND_REGISTERED_HTTP_ROUTES`, `BOXPP_VALIDATE_*`, `BOXPP_PASS_*`,
`BOXPP_PARAM_TYPE_*` — is **internal implementation**. Do not call it from endpoint
files. When extending, add or adjust an internal impl macro and route to it through
the arg-count dispatcher, keeping `BOXPP_GET` / `BOXPP_POST` as the sole entrypoints.

### Parameter type tokens

Valid tokens: `body | headers | query | multipart | pathParams | response`.

- `response` is special: it selects a **raw** handler that receives a
  `Pistache::Http::ResponseWriter` and returns `void` (no typed `HttpResult`,
  and — for `BOXPP_GET` — no auth check is injected). Used for endpoints whose YAML
  response is a bare description with no typed model.
- All other tokens select a **typed** handler returning
  `boxpp::HttpResult<ResponseType>`, with the auth check injected.

Dispatch is by argument count (`BOXPP_GET_INLINE_MACRO`) and, for the 4-arg GET and
8-arg POST forms, by inspecting the parameter-type token
(`BOXPP_GET_DISPATCH_4` / `BOXPP_POST_DISPATCH_8`).

## What a typed macro expands to (mental model)

Each macro emits three things in the endpoint translation unit:

1. A `RouteHelper_<LINE>` struct inheriting the current service, declaring the
   handler you then define.
2. A `RouteReg_<LINE>` struct whose constructor pushes a `{method, path, lambda}`
   entry into the per-service route registry, plus a static instance that runs that
   registration at program start.
3. The open signature of your handler, which you complete with `{ ... }`.

The registration lambda, per request, in order:

1. Runs the endpoint's auth check (`BOXPP_ENDPOINT_..._AUTH_CHECK`) — `jwt`,
   `api_key`, or no-op, driven by the service spec.
2. Runs each `BOXPP_VALIDATE_<type>` for declared params; a validation failure sends
   `400 Bad_Request` with a descriptive message and `return`s.
3. Times the handler with `std::chrono::steady_clock`.
4. Calls your handler and passes the result to `BOXPP_SEND_TYPED_RESPONSE`.

The routes are bound to the router by the generated `setupRoutes()` via
`BOXPP_BIND_REGISTERED_HTTP_ROUTES` (supports GET/POST/PUT/DELETE/PATCH).

> The macros use `reinterpret_cast` from the base service pointer to the
> `RouteHelper_<LINE>` type. This is intentional and relies on the helper being an
> empty derived type. Do not add data members to route helpers, and do not
> restructure the inheritance without understanding this cast.

## Validation macros

`BOXPP_VALIDATE_headers/body/query/multipart/pathParams` each build the appropriate
`boxpp` reader from the Pistache request and call `Model##Validator::create(...)`.
On error they send `400` and `return`. Body parsing is dispatched at compile time by
`boxpp_parse_body<IsProto, ...>`: protobuf when the endpoint's request MIME is
`application/x-protobuf`, otherwise JSON via `boxpp::NlohmannJsonReader`. The
`NullProtoMessage` stub exists so JSON-only endpoints still satisfy the
`_REQUEST_PROTO` token referenced unconditionally by `BOXPP_VALIDATE_body`.

`BOXPP_GET_WITH_PATH` converts Pistache `:param` syntax to boxpp `{param}` and feeds
both path params and the query string into a single query model
(`BOXPP_VALIDATE_query_with_path`).

## Authorization

Auth is a macro injected from the service spec's `authorization:` field, not
hand-written per handler:

- `BOXPP_AUTHORIZE_JWT` (`JwtAuthorization.hpp`): requires `Authorization: Bearer
  <token>`, verifies the `header.payload` HMAC-SHA512 signature against
  `authSettings->jwt_hs512key()`, and checks `exp`. Sends `401` on any failure.
  The JWT parsing is hand-rolled (base64url + manual `exp` extraction) — it verifies
  signature and expiry only; it does not validate `iss`/`aud`/`nbf` or algorithm
  header. Treat that as the current contract; broadening it is a security change.
- `BOXPP_AUTHORIZE_API_KEY` (`ApiKeyAuthorization.hpp`): requires `X-API-Key` equal
  to `authSettings->api_key()`. Sends `401` on missing/mismatch.

Both `return` from the handler on failure, so they must run in a `void`-returning
context (the registration lambda), which is why `response`-token GET routes skip the
auth injection — keep that in mind if you add auth to a raw route.

## Serialization

`boxpp_serialize_model<Model, Validator>(model, mimeType)`:

- `application/json` → registers the nlohmann writer once
  (`ensureNlohmannJsonWriterRegistered`, idempotent via a swallowed re-register), and
  serializes via the generated `Validator::write<nlohmann::json>`.
- otherwise (e.g. `application/x-protobuf`) → `Validator::write<std::string>`.
- On writer error it **throws** `std::runtime_error`. A handler-thrown exception
  becomes a Pistache/HTTP failure; do not rely on it as a normal error path — use
  `HttpResult` error construction for expected errors.

`BOXPP_SEND_TYPED_RESPONSE`:

- error result → `boxpp_make_error_response(error, ms)` as JSON with `debug_data`.
- success result → serialize the model, then `boxpp_inject_debug_data` adds
  `{"debug_data": {"handler_fn_ms": <int>}}` to JSON responses (best-effort; if the
  body is not JSON it is returned unchanged).

`handler_fn_ms` timing and `debug_data` injection are part of the observed response
contract — see `06-failure-handling-and-observability.md`.

## Adding or Changing a Route Macro

1. Prefer extending an internal impl macro; keep `BOXPP_GET`/`BOXPP_POST` the only
   public entrypoints.
2. Update the arg-count selector and the token dispatcher tables consistently
   (`BOXPP_GET_IMPL4_*`, `BOXPP_POST_IMPL8_*`).
3. Preserve the fixed per-request order: auth → validate → time → handle → send.
4. Do not change `HttpResult`'s deleted copy/move or add members to route
   helpers.
5. Because these macros are compiled into every endpoint TU of every service, verify
   at least one consumer still compiles before handoff.
