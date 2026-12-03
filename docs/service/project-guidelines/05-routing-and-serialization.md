# Routing And Serialization

`HttpRoutes.hpp` is the largest and most intricate public header in the service
runtime. It is a header-only macro layer that turns terse endpoint declarations
into registered Pistache routes with validation, authorization, timing, and typed responses. Read
this before adding a macro variant or touching request/response handling.

## The public macro (the only one endpoint files should use)

```text
BOXPP_HTTP(ServiceType[, Model1, kind1[, Model2, kind2[, Model3, kind3]]])
```

The endpoint is `http/<server>/<method>/<path>` in the service spec; its
generated endpoint header defines the server, the method
(`BOXPP_ENDPOINT_<op>_METHOD`), the route as Pistache matches it
(`_ROUTE`, `/notes/:public_id`) and as the parameters are read from it
(`_PATTERN`, `/notes/{public_id}`). The macro takes only the validated
parameters, so the path is written once — in the spec.

Everything else in the header — `BOXPP_HTTP_0..3`, `BOXPP_HTTP_REGISTER_`,
`BOXPP_HTTP_VALIDATE_*`, `BOXPP_DEFINE_ROUTE_TYPES`,
`BOXPP_BIND_REGISTERED_HTTP_ROUTES`, `BOXPP_VALIDATE_*`, `BOXPP_PASS_*`,
`BOXPP_PARAM_TYPE_*` — is **internal implementation**. Do not call it from endpoint
files.

### Parameter kinds

`body | headers | query | multipart | pathParams`. A `query` model receives the
path parameters (`{name}` in the spec's path) and the query string together. All
handlers are typed: they return `boxpp::HttpResult<ResponseType>`, with the auth
check injected. Dispatch is by argument count (`BOXPP_HTTP_PICK_`).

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

The generator converts the spec's `{param}` to Pistache `:param` for the route and feeds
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

1. Prefer extending an internal impl macro; keep `BOXPP_HTTP` the only
   public entrypoint.
2. Keep the arg-count selector (`BOXPP_HTTP_PICK_`) and `BOXPP_HTTP_0..3`
   consistent; the method and path stay in the generated endpoint header.
3. Preserve the fixed per-request order: auth → validate → time → handle → send.
4. Do not change `HttpResult`'s deleted copy/move or add members to route
   helpers.
5. Because these macros are compiled into every endpoint TU of every service, verify
   at least one consumer still compiles before handoff.
