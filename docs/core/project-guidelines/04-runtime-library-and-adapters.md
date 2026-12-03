# Runtime Library And Adapters

The runtime library is what generated code and consumers link against. Its API is
a contract; keep it stable and `noexcept`.

## Layering

```
generated <Type>Validator  ──uses──▶  field/object validators  ──read via──▶  IDataReader
       │                                                                          ▲
       └──serialize via──▶  IDataWriter  ◀──────────────── concrete adapters ─────┘
                                    ▲
                     ReaderFactory / WriterFactory ──▶ AdapterRegistry (MIME → factory)
```

## Core Interfaces

| Interface | Header | Contract |
| --- | --- | --- |
| `IModel` | `core/include/boxpp/model/model.hpp` | Base for all generated models; immutable; only its validator constructs it. Provides `Ptr`/`CPtr` = `shared_ptr<[const] IModel>`. No read/write methods. |
| `IModelValidator<ModelT>` | `core/include/boxpp/model/model_validator.hpp` | Factory: `create(IDataReader&)` and templated `create(mimeType, data)` via `ReaderFactory`. |
| `IDataReader` | `core/include/boxpp/adapters/data_reader.hpp` | Field extraction only — does not validate. Every accessor is `noexcept` and returns `std::optional<std::string>` as an error channel. |
| `IDataWriter` | `core/include/boxpp/adapters/data_writer.hpp` | Field emission; serialization "never fails" because models are valid by construction. |
| `IFieldValidator` | `core/include/boxpp/validators/field_validator.hpp` | `validate(const IDataReader&) const noexcept` + name/optional/nullable introspection. |
| `IObjectValidator` | `core/include/boxpp/validators/object_validator.hpp` | Whole-object `validate(const IDataReader&)`. |
| `IHttpTransport` | `core/include/boxpp/client/http_transport.hpp` | Client-side sync `get`/`post`; inject a concrete impl into generated clients. |

## Result Types

- `CreateResult<ModelT>` — `{ shared_ptr<ModelT> model; optional<string> error; }`
  with `ok()` (`core/include/boxpp/model/model_validator.hpp`).
- `WriteResult<DataT=void>` — `{ optional<string> error; optional<int64_t> id;
  optional<DataT> data; }`; the `void` specialization drops `data`. `id` carries
  an inserted SQL row id for sqlpp writes.
- `ClientResult<T>` / `ClientVoidResult` — `{ data; error; statusCode; }` for the
  generated HTTP client (`core/include/boxpp/client/http_transport.hpp`).

The uniform shape is **error-as-value**: check `.ok()` / `error`, never
`try/catch`. This is the whole point of the "No exceptions" design goal.

## Adapter Registry And Factories

`AdapterRegistry` (`core/include/boxpp/adapters/adapter_registry.hpp`) is a singleton mapping
MIME type → reader/writer factory. Concrete adapters self-register during static
initialization (in their `.cpp`). Selection is templated on the payload type:

- `createReader<T>(mimeType, data)` — `T = std::string` uses the string-reader
  map; a `google::protobuf::Message` subclass uses the protobuf-reader map; any
  other `T` is a `static_assert`.
- `createWriter<T>(mimeType, output)` — protobuf messages use the protobuf-writer
  map; everything else (nlohmann/RapidJSON) uses the type-erased JSON-writer map.

Registering the same MIME type twice **throws** `std::runtime_error` (the one
deliberate throw, at static-init time — a programming error, not a data error).

Consumers normally never touch the registry directly: they call
`SomeValidator::create<Reader>(...)` / `write<T>(...)`, which route through the
factories.

## Available Adapters

| MIME / source | Reader | Writer |
| --- | --- | --- |
| `application/json` | `NlohmannJsonReader` **or** `RapidJsonReader` (compile-time) | matching JSON writer |
| `application/x-protobuf` | `ProtobufMessageReader` | protobuf writer |
| URL path + query | `UrlParamsReader` (path pattern + path + query) | — |
| `multipart/form-data` | `PistacheFormDataReader` | — |
| HTTP headers | `PistacheHeaderReader` | — |
| MySQL row/result (sqlpp11) | `MysqlSqlppRowReader`, `MysqlSqlppResultReader` | `MysqlSqlppRowWriter` |
| PostgreSQL row/result (sqlpp11) | `PostgresSqlppRowReader`, `PostgresSqlppResultReader` | `PostgresSqlppRowWriter` |

Adapter folders are named **source first, then library**:
`adapters/<where the data comes from>/<library>/` — `adapters/json/nlohmann/`,
`adapters/json/rapidjson/`, `adapters/redis/redis_plus_plus/`, `adapters/mysql/sqlpp/`,
`adapters/postgres/sqlpp/`. A new source or library gets its own folder; code shared by
several sources lives in `adapters/detail/` and is not public API.

The SQL adapters differ per database only where the databases differ:

| | MySQL | PostgreSQL |
| --- | --- | --- |
| `boolean` field | boolean column or `TINYINT(1)` 0/1 (ddl2cpp emits an integer column for MySQL `BOOL`) | `BOOLEAN` column only |
| Inserted row id | `mysql_insert_id()` (sent with every INSERT reply) | `INSERT … RETURNING id` for an integer `id` column (PostgreSQL replies to a plain INSERT with a row count only), else 0 |

Time columns follow boxpp's types: a DATETIME/TIMESTAMP/DATE column is read as,
and written from, **milliseconds since the Unix epoch** (`timestamp`), and a
duration column as milliseconds (`ms`), whatever the column's own precision.

Everything else (NULL as absent field, numeric range checks, JSON text columns,
INSERT/UPDATE building, `skip()`, `must_not_insert`/`must_not_update`) is shared.

`UrlParamsReader` URL-decodes path params and validates path + query against a
single model (root `README.md` "Path and Query Parameters").

## HTTP Client Transport

`IHttpTransport` is a minimal synchronous `get`/`post` interface with a default
10s timeout. `CurlTransport` (libcurl) and `ServiceProcess` are compiled only when
`BOXPP_BUILD_CURL_TRANSPORT` is on **and** CURL is found; guard any code that
assumes them with `BOXPP_HAS_CURL_TRANSPORT`. Generated clients take an
`IHttpTransport&`/pointer so unit tests inject a mock — do not hardcode libcurl in
generated or library code paths that must build without CURL.

## Invariants To Preserve

- Field/object/reader/writer/validator methods stay `noexcept` and return errors
  as values.
- Models remain immutable with private constructors and a `friend` validator.
- Adding a new adapter means: header in `core/include/boxpp/adapters/…`, impl + static
  registration in `core/src/adapters/…`, a `core/tests/adapters/…` suite, and (if it needs
  linking) an entry in `BOXPP_SOURCES` in `core/CMakeLists.txt`.
- Static registration objects must survive linking — tests link the library with
  `-force_load` / `--whole-archive` for exactly this reason (`core/CMakeLists.txt`).
