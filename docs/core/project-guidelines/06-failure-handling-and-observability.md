# Failure Handling And Observability

boxpp has no runtime service, logging, or metrics of its own. "Failure handling"
here means the library's error model and the generators' fail-fast behavior.

## Runtime Error Model (no exceptions)

The library is designed `noexcept`; errors are **returned, not thrown** (root
`README.md` "What we want": "No exceptions").

| Layer | Success | Failure |
| --- | --- | --- |
| Field access (`IDataReader`) | value filled, `std::nullopt` returned | `std::optional<std::string>` error message |
| Field/object validation | `std::nullopt` | error string describing what/where failed |
| Model creation | `CreateResult.model != nullptr`, `error == nullopt` | `model == nullptr`, `error` set |
| Serialization (`write<T>`) | `WriteResult.error == nullopt` | `error` set (rare — valid-by-construction) |
| HTTP client | `ClientResult.ok()` (`data != nullptr`, no error) | `error` + raw `statusCode` |

Rules:

- Do not add `throw` to reader/writer/validator hot paths. Propagate an error
  string instead. Error messages should name the field and the constraint that
  failed so callers get "exactly what went wrong and where."
- Callers check `.ok()` / `error`; never wrap library calls in `try/catch` as a
  control-flow mechanism.

## The Deliberate Throw

`AdapterRegistry::register*` throws `std::runtime_error` on a **duplicate MIME
registration** (`core/include/boxpp/adapters/adapter_registry.hpp`). This is a programmer
error surfaced at static-init time, not a data-validation failure. Keep it — do not
convert it to a silent no-op that would let two adapters fight over a MIME type.

## Generator Fail-Fast

- `model_validator_code_generator.py` exits non-zero on a missing root `type:`,
  an invalid enum kind, or a parse error (`main()` catches and returns 1).
- `external_type_code_generator.py` **warns and skips** an invalid external spec
  (missing `name`/`transport_type`/`cpp.wrap`/`{value}`) rather than aborting —
  the type simply will not resolve later. Prefer surfacing these warnings in CI
  output.
- `cmake/GenerateValidators.cmake` / `GenerateProtos.cmake` turn any non-zero
  generator exit into a CMake `FATAL_ERROR`, so a broken spec breaks the build.

## Observability

- The only "observability" is generator stdout/stderr (`print(...)` progress and
  warnings) and clang-format being silently skipped when absent
  (`_run_clang_format`). Do not assume clang-format ran on generated output.
- There is no committed CI pipeline; verification is
  local (see `07-testing-and-verification.md`). If CI is added, route generator
  warnings and test results to it.

## Do Not

- Do not log payload contents from adapters — even though there are no secrets in
  this repo, adapters run inside consumer services that do handle sensitive data.
- Do not swallow a generator error into a partial/empty output file; fail the
  build so consumers never link half-generated code.
