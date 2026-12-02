# AI Review Guidelines

Compact entrypoint for AI-powered reviews of boxpp core (`core/`, `tools/`,
`cmake/`). Load deeper `docs/core/project-guidelines/` files for the changed area.
Service-runtime reviews use `docs/service/ai/review-guidelines.md`.

## First Pass

- `docs/core/project-guidelines/README.md`
- `01-project-map.md`
- `03-spec-and-codegen.md` (codegen changes)
- `04-runtime-library-and-adapters.md` (library changes)
- `05-consumer-integration.md` (anything consumer-facing)
- `07-testing-and-verification.md`
- `08-pr-review-and-change-actualization.md`
- `09-anti-patterns-and-transition-guidance.md`
- `10-code-conventions-and-idioms.md`
- Root `README.md` for the intended API/philosophy

## Review Priorities

1. Contract stability — spec dialect, generated code shape, and `boxpp::` runtime
   API changes are explicit and justified (all consumer-facing).
2. `noexcept` / error-as-value discipline preserved (no new `throw`).
3. Generated ↔ runtime lockstep: new emitted constructs have runtime support +
   `core/tests/spec/` fixture + test.
4. Both JSON adapters build/test for adapter-touching changes.
5. No committed generated code; optional deps (libcurl/protobuf) properly guarded.
6. Blast-radius tests; note residual risk when infra blocks verification.
7. Project fit: C++17 / CMake / Conan / Python-generator shape.

## Common Findings

- README claims a construct the generators don't emit (or vice versa) — trust code.
- A `throw` added to a reader/writer/validator path.
- Generator change with no fixture; emitted code that doesn't compile.
- Only one JSON adapter verified for an adapter change.
- Generated files (`*.pb.*`, `*.proto`, `generated/`) added to git.
- libcurl assumed without `BOXPP_HAS_CURL_TRANSPORT`.
- Silent rename of emitted file/method — breaks consumers.
- Relying on clang-format having run, though no `.clang-format` is committed.
- New required generator tool without a consumer-integration note.

## Wisdom

- Evolution is mostly cross-cutting — the legacy C++ generator
  (`boxpp_codegen`/`SchemaParser.cpp`) → Python `tools/`; C++-only → C++/JS/QML
  clients.
- The model generator uses a hand-written YAML subset parser on purpose (to match
  the legacy parser); other generators use PyYAML. Do not "unify" carelessly.
- Service specs accept three input shapes (minimal / compact `method/path` /
  Swagger 2.0).
- JSON adapter is compile-time, single-linked, by design (smaller binary, no extra
  indirection).
- Duplicate MIME registration throws on purpose — it's a programmer error.

## Severity

- **High:** breaking dialect/generated-shape/runtime API without note; `throw` in a
  `noexcept` path; committed generated code; removing the duplicate-registration
  guard.
- **Medium:** single-adapter verification; new required build tool undocumented;
  emitted code that fails to compile.
- **Low:** missing fixture for a minor tweak; README/code drift on a detail;
  formatting nits; comment noise.

## Maintenance

After substantive reviews, add durable lessons here as patterns. If a lesson
changes general project behavior, update the matching project-guidelines file and
root `README.md`.
