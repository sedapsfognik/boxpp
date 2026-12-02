# Anti-Patterns And Transition Guidance

Apply transitions when touching the affected area or when risk blocks the task.
Do not require repo-wide cleanup in every PR.

## Runtime Library

| Anti-pattern | Why harmful | Transition |
| --- | --- | --- |
| Throwing from a reader/writer/validator | Breaks the `noexcept` no-throw contract consumers rely on | Return `std::optional<std::string>` error |
| `try/catch` around library calls for control flow | Fights the error-as-value design | Check `.ok()` / `error` on `CreateResult`/`WriteResult`/`ClientResult` |
| Mutating a model after creation / adding setters | Breaks immutability + valid-by-construction guarantee | Create a new model via the validator |
| Runtime nlohmann↔RapidJSON selection | Both adapters compiled = bigger binary, extra indirection | Keep compile-time `BOXPP_USE_RAPIDJSON_ADAPTER` selection |
| Hardcoding libcurl in library/generated code | Fails builds without CURL | Depend on `IHttpTransport`; guard concrete impls with `BOXPP_HAS_CURL_TRANSPORT` |
| Removing the duplicate-registration throw | Two adapters silently claim one MIME type | Keep the fail-fast `std::runtime_error` at static init |

## Codegen

| Anti-pattern | Why harmful | Transition |
| --- | --- | --- |
| Committing files under `generated/` / `*.pb.*` / `*.proto` | Generated code is a build product; drifts from specs | Rely on build-time regeneration; keep `.gitignore` intact |
| Changing emitted file names / method shape silently | Breaks every consumer build | Treat as a contract change: note it, update `README.md` + `03`/`05`, check `cmake/BoxppCodegen.cmake` and the service runtime's settings codegen |
| A generator change with no `core/tests/spec/` fixture | Regressions ship uncaught | Add a fixture + a test that compiles/exercises the output |
| Adding a new required tool to a generator | Breaks consumer builds that lack it | Document in `05-consumer-integration.md`; make optional if possible |
| Forking a second spec dialect or validation taxonomy | Fragments the contract | Extend the existing dialect additively; write a decision record |
| Assuming clang-format ran on generated output | It is skipped silently when absent | Do not depend on formatting for correctness |

## Build / Packaging

| Anti-pattern | Why harmful | Transition |
| --- | --- | --- |
| No committed `.clang-format` while `boxpp_core_format` runs `-style=file` | Formatting is non-reproducible standalone (relies on a parent/ambient config) | Commit a `.clang-format` matching the current 2-space Allman style, or make the format target explicit about its style source |
| Bumping a Conan dep without rebuilding both adapters + tests | Silent ABI/behavior drift | Rebuild nlohmann + RapidJSON configs and run `ctest` |

## Pattern Evolution (history, not mess)

| Family | Legacy / source | Current direction |
| --- | --- | --- |
| Code generation | C++ `boxpp_codegen` / `SchemaParser.cpp` | Python generators in `tools/` (see model generator docstring) |
| Service spec input | minimal boxpp `operations:` list | also compact `method/path` keys and Swagger 2.0 `paths:` — all three accepted |
| Output languages | C++ only | C++ + JavaScript + QML client/model generators |
| Model YAML parsing | hand-written subset parser (mirrors `SchemaParser.cpp`) in the model generator | PyYAML in newer generators (enum/external/service) — do not "unify" without care; the model parser intentionally matches the legacy subset |

These are deliberate evolutions. When extending, follow the current direction and
migrate legacy only in code you already touch.
