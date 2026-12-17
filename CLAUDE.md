# boxpp

boxpp is a YAML-spec-driven C++ service framework. You write YAML specs (models,
types, enums, services); Python generators turn them into immutable, validated
C++ models and a service skeleton; the runtime libraries run it.

| Path | What it is |
| --- | --- |
| `core/` | `boxpp::core` (C++17): readers/writers, validators, adapter registry, HTTP client transport. Tests for everything live in `core/tests/` |
| `tools/` | `tools/boxpp <command>`: every generator and the database tool (`db new/snapshot/check`), needing Python 3 and PyYAML. The code is one package, `boxpp_codegen/`: `spec/` reads and checks specs, `emit/` writes the files, `common/` holds naming, output and errors |
| `cmake/` | `BoxppCodegen.cmake`: `boxpp_generate_protocol()`, `boxpp_generate_sql_tables()` |
| `service/` | `boxpp::service` (C++20): lifecycle, HTTP (Pistache), WebSocket (Beast), RabbitMQ, Telegram, chron, MySQL/PostgreSQL/Redis; settings specs in `service/settings/`; Terraform modules in `service/infra/` |
| `spec/types/` | boxpp's own derived types: `uuid`, `base64`, `timestamp`, `ms` |
| `examples/demo_service/` | The reference service: every transport and both databases; its `CLAUDE.md` says how to build and run it |
| `examples/ledger_service/` | A double-entry ledger on boxpp (`src/logic/` and `src/storage/` hold the ledger itself; PostgreSQL, HTTP, RabbitMQ, chron). Builds standalone with its own Docker image; its `CLAUDE.md` says how |
| `README.md` | The human API tour. When it disagrees with the code, the code is right; fix the README |
| `VISION.md` | A parked, outdated draft of a future README and the open follow-ups. Ideas, not the contract; never cite it as a decision |
| `TODO.md` | Ideas the owner collects for later. Not decisions: an item becomes work only after its design is agreed |

Area rules load automatically from `.claude/rules/` when you touch matching files:
`spec-dialect.md` (the YAML language and the owner's decisions), `codegen.md`,
`core-runtime.md`, `service-runtime.md`, `testing.md`, `cpp-code.md` (every C++ file).
Procedures are skills:
`boxpp-review`, `scale-transport`, `run-demo`.

## Hard rules

- **The contract is the spec dialect, the generated code shape and the `boxpp::`
  API.** Change them deliberately and say so; consumers regenerate on every build.
- **The owner's design decisions are final** (`.claude/rules/spec-dialect.md`,
  "Decided"). Don't propose the rejected alternatives again.
- **Design first.** For a new feature or a change to the dialect, propose the
  design and wait for approval before writing code.
- **Never commit generated code** (`**/generated/`, `*.pb.*`, `*.proto`) and never
  edit it: change the spec or the generator.
- **No throw, no crash, anywhere** (`.claude/rules/cpp-code.md`, "No throw" and "No crash";
  `tools/boxpp-nothrow` checks them): errors are values (`std::optional<std::string>`,
  `CreateResult`, `WriteResult`); a library that throws is caught at the one call that uses it
  (`try // nothrow: <library>`); functions are `noexcept`; nothing is undefined behaviour:
  `.at()` or checked access (`<boxpp/CheckedAccess.hpp>`) instead of `[]`, `front()`, `substr`. A
  programming error is `boxpp::fatal`, which aborts.
- **Every declared resource is required**, and endpoints name theirs in the spec key.
  No optional resources, no runtime "is it configured?" fallbacks.
- **Never commit or log secrets**: JWT/API keys, DB/Redis/RabbitMQ passwords, bot
  tokens, full payloads. Before every commit, scan the staged diff for any token
  or key you were given in the session. Settings files with real values and
  Terraform state are never committed.
- **Commit and push only when asked.** "Commit and push" means both.
- **Strong types have no conversions**, derived types and models only narrow, and
  the only way back to an ancestor model is the explicit `XxxValidator::to<Ancestor>()`, by
  value, for every ancestor.
  A number-based strong type has its root primitive's arithmetic; every result is
  the primitive, typed again only through `create()`.
- **Style:** `boxpp::` namespace, trailing-underscore members, 2-space Allman braces.
- **One thing per file, headers are pure interfaces** (`.claude/rules/cpp-code.md`, "Files";
  `tools/boxpp-layout` checks it): one class, enum or function set per file, named after it in
  PascalCase; `.hpp` declares (`= default` included), `.cpp` defines, `.tpp` holds template bodies;
  never `.h`; `.hpp`/`.cpp` side by side under `src/`. No construct a reader must decode
  ("Readable at first sight": no metaprogramming, no immediately-invoked lambdas, no abbreviations).
- **C++ code** (`.claude/rules/cpp-code.md`): only fixed-width integers (`std::int32_t`, never
  `int`, `long` or `std::size_t`); every unchanged variable `const`, initialised in one statement
  (designated initialisers in C++20); enums only from the spec's YAML, never hand-written or
  synchronised from C++; no throw and no crash (see the first rule).
- **Names:** camelCase functions and variables, PascalCase types, `_` after members,
  UPPER_CASE macros; never snake_case. `tools/boxpp-tidy` / `docker build --target tidy`
  checks it as errors (`.claude/rules/cpp-code.md`, "Names").
- **Formatting:** `.clang-format` is the style; run `tools/boxpp-format` before every commit (the
  pre-push hook checks it). Designated initialisers with several members end with a trailing comma
  (one member per line); every `if`/`for`/`while` body is braced; no `clang-format off/on`.

## Build and test

Build and test **in Docker only**, from the repository root. The image builds the
demo and every test target, then runs the Python and C++ suites (MySQL, PostgreSQL
and Redis are started inside the tester stage):

```sh
docker build -f examples/demo_service/docker/Dockerfile.builder -t demo-service --progress=plain .
```

Keep the build log visible to the user in a terminal tab (`run-demo` skill). Quick
loop for generator work, without Docker:
`python3 -m unittest discover -s core/tests/tools -p 'test_*.py'`.

A change is verified when this build is green. Report the test counts, and say
plainly what you did not run.

## Keeping these docs true

In the same change, update the file that owns the fact you changed:

| You changed | Update |
| --- | --- |
| Spec dialect, a transport key, a family rule, an owner decision | `.claude/rules/spec-dialect.md` + `README.md` |
| A generator, CMake codegen wiring, emitted files | `.claude/rules/codegen.md` |
| `core/` API, adapters, the error model | `.claude/rules/core-runtime.md` + `README.md` |
| A C++ coding rule (integers, const, enums, errors) | `.claude/rules/cpp-code.md` |
| `service/` lifecycle, routing macros, settings contract | `.claude/rules/service-runtime.md` + `README.md` |
| Test layout, the Dockerfile's test stages | `.claude/rules/testing.md` |
| Demo build/run, Terraform, migrations | `examples/demo_service/CLAUDE.md`, `run-demo` skill |

Rules state invariants and point to the code; don't copy field lists or signatures
into them. Keep each rule once, in the file that owns it.
