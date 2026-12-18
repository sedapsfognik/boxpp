---
paths:
  - "core/include/**"
  - "core/src/**"
  - "core/CMakeLists.txt"
  - "core/conanfile.txt"
---

# boxpp core runtime (`boxpp::core`, C++17)

Generated validators read through `DataReader` and write through `DataWriter`;
concrete adapters implement both and register by MIME type in `AdapterRegistry`.
A strict model (a settings model) asks its reader for a key it has no field for,
`DataReader::unknownField(known)`: the JSON readers list their object's keys; a reader that can't
(a query string, a row) finds none (the default, `DataReader.cpp`).
Headers and sources sit side by side under `core/src/boxpp/` (the include root); include each
header you use (there is no umbrella header). Headers under `detail/` are
not public.

## Error model

- Everything at the field/object boundary is `noexcept` and returns errors as
  values:
  - readers and validators: `std::optional<std::string>`
  - model creation: `CreateResult<T>` (`model`, `error`, `ok()`)
  - writing: `WriteResult<T>` (`error`, `id` for an inserted SQL row, `data`)
  - client calls: `ServiceClientResult<T>` / `ServiceClientVoidResult` (a boxpp service's client, read by
    the result macros) and `ClientResult<T>` / `ClientVoidResult` (a `third_party: true` spec's), the same
    fields: `data`, `error`, `statusCode`
  - committing a writer: `CommitResult` (`id`, `error`, `ok()`): a database or
    Redis error comes back here, caught at the one call that runs it
- An error message names the field and the constraint that failed.
- Nothing throws (`cpp-code.md`, "No throw" and "No crash"). Registering a MIME type
  twice in `AdapterRegistry` is a programming error at static initialisation:
  `boxpp::fatal` aborts. `ensureNlohmannJsonWriterRegistered()` uses
  `registerJsonWriterIfAbsent`, never a duplicate registration.
- No `try/catch` as control flow around library calls; check `.ok()` / `error`.
- Text to a number goes through `boxpp::detail::numberFromText` (`adapters/detail/NumberText.hpp`,
  `std::from_chars`, the whole text); indexed and keyed access through `<boxpp/CheckedAccess.hpp>`.
- Never log payloads from an adapter. Adapters run inside services that handle
  sensitive data.

## Adapters

- Folders are named for the source the data comes from: `adapters/json/` (`NlohmannJson*`,
  `RapidJson*`), `adapters/sql/` (`MysqlSqlpp*`, `PostgresSqlpp*` and their shared
  `SqlppRow*Base`, `SqlppResultReaderBase`), `adapters/http/` (Pistache headers, form data, URL
  parameters), `adapters/protobuf/`, `adapters/redis/`, `adapters/text/`
  (`SpaceSeparatedStringReader`, used by the Telegram arguments). Code shared between sources goes
  in `adapters/detail/`, code private to one source in its own `detail/`.
- **Exactly one JSON adapter is compiled**, chosen at build time with
  `BOXPP_USE_RAPIDJSON_ADAPTER` (default nlohmann). Never select between them at
  runtime. A change that touches adapters must build and pass with both.
- Adapters self-register in their `.cpp` during static init. The tests link the
  library with `--whole-archive` / `-force_load` so those objects survive. If a
  test can't find a reader, suspect the linking before the registry. A program
  linked normally can lose them: code that writes JSON through the registry
  calls `boxpp::ensureNlohmannJsonWriterRegistered()` first (the service's
  routes and the generated C++ client do).
- A new adapter needs:
  - its class in `core/src/boxpp/adapters/<source>/<Name>.hpp`, with the bodies and the
    registration in `<Name>.cpp` beside it (`core/CMakeLists.txt` compiles every `.cpp` under
    `src/boxpp`; a JSON adapter is filtered by the configuration)
  - a suite under `core/tests/adapters/<source>/`
- MySQL and PostgreSQL share `adapters/sql/SqlppRow*Base` and `SqlppResultReaderBase` and differ only where
  the databases do:
  - booleans: MySQL also accepts `TINYINT(1)`
  - the inserted id: MySQL uses `mysql_insert_id()`, PostgreSQL `RETURNING id`

  Time columns are read and written as ms since the epoch (`timestamp`), and
  durations as ms (`ms`). Change one database and you verify both.
- `pattern` uses Boost.Regex, never `std::regex`: libstdc++'s regex recurses per
  character and crashed on a ~100 KB value.
- Generated validators write a nested model or an array field, and every model its `toJson()`, as
  JSON text through `boxpp::writeJsonText` / `boxpp::JsonArrayText` (`model/JsonText.hpp`,
  `model/JsonArrayText.hpp`, defined in their `.cpp` files), with the JSON adapter the build compiles:
  the JSON library is compiled in core, never in a generated file. In the RapidJSON
  configuration core doesn't use nlohmann at all.

## Optional pieces

- `CurlTransport` and `ServiceProcess` are built only when CURL is found
  (`BOXPP_BUILD_CURL_TRANSPORT`). Guard any code that needs them with
  `BOXPP_HAS_CURL_TRANSPORT`. Generated clients depend on `HttpTransport`,
  never on libcurl.
- `CurlTransport` keeps connections alive: it pools the curl handles of finished calls
  (`curl_easy_reset` clears their options, not their connections), so one instance shared by
  every client and thread reuses its connections. Never make a transport per call.
- boxpp's own strong types (`boxpp::Uuid`, `boxpp::Base64`) are generated by
  `boxpp_core_types_codegen` into `<boxpp/types/Uuid.hpp>` and `<boxpp/types/Base64.hpp>`.
  Their free functions are hand-written beside them: `<boxpp/types/UuidGeneration.hpp>`
  (`generateUuid()`) and `<boxpp/types/Base64Encoding.hpp>` (`encodeBase64()`, `decodeBase64()`).

## Invariants

- Models stay immutable, with a constructor that takes the model's `ConstructKey`, which only
  its validator (the key's friend) can make, so only the validator builds one. Never add setters.
- When a generator emits something new, the runtime support and a test land in
  the same change.
- Dependencies are in `core/conanfile.txt` (core only) and the root
  `conanfile.txt` (everything). Bumping one means rebuilding with both JSON
  adapters.
- `HttpClientResponse.headers`: the response's headers by lower-cased name, filled by `CurlTransport` (it doesn't follow redirects, so a 302's `location` is there). Added for billing_service (UnityFinance's redirect), 2026-12-14.
