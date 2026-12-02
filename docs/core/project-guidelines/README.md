# boxpp Core Project Guidelines

This package describes how boxpp core (`core/`, `tools/`, `cmake/`) is built,
generated from, and consumed. It is the project-specific technical entrypoint for
humans and AI agents. The service runtime (`service/`) has its own package under
`docs/service/project-guidelines/`.

boxpp core ("define once, validate") is two things:

1. A **runtime C++ library** (`boxpp::core`) of data readers/writers, field and
   object validators, an adapter registry, and an optional HTTP client transport.
2. A **codegen toolchain** (`tools/*.py`) that turns YAML specs into C++ models,
   validators, enums, `.proto` files, service interfaces, and C++/JS/QML clients.

The single-source-of-truth idea: *write a YAML spec once, get validated,
serializable, immutable model classes* (see root `README.md`).

## What This Package Is

- Project reality: a C++17 library plus Python generators, wired with
  CMake + Conan, tested with GTest, formatted with clang-format.
- Navigation layer: short files that tell an agent where to look before changing
  the runtime library, the generators, or the consumer contract.
- Installable agent templates: passive `AGENTS.md`, `CLAUDE.md`, and Cursor rules
  under `agent-entrypoints/` (Cursor rules are **not** auto-installed).
- Actualization contract: when code changes technical reality, update the matching
  guideline in the same task.

## What This Package Is Not

- It is not team process (issue tracking, chat handoff, commit policy).
- It is not a replacement for root `README.md` (the philosophy/API tour).
- It is not a place for secrets, tokens, or production payloads (there are none in
  this repo today; keep it that way).

## Source Priority

1. Current C++ headers/sources under `core/include/boxpp/` and `core/src/`, `tools/*.py`,
   `CMakeLists.txt`, `core/CMakeLists.txt`, `cmake/*.cmake`, and `core/tests/` win
   for **current** behavior.
2. Root `README.md` wins for **intended** philosophy and the public API tour;
   when README prose and code disagree, trust the code and fix the README.
3. Consumer wiring in this repository (`cmake/BoxppCodegen.cmake`, `service/`,
   `examples/demo_service/`) is the reference for how generation is invoked in
   practice — confirm locally before citing.
4. This package explains the project model and must be updated when the above
   change.

## Reading Order

1. `00-guideline-model.md`
2. `01-project-map.md`
3. `02-build-and-dependencies.md`
4. `03-spec-and-codegen.md`
5. `04-runtime-library-and-adapters.md`
6. `05-consumer-integration.md`
7. `06-failure-handling-and-observability.md`
8. `07-testing-and-verification.md`
9. `08-pr-review-and-change-actualization.md`
10. `09-anti-patterns-and-transition-guidance.md`
11. `10-code-conventions-and-idioms.md`

For AI reviews: `docs/core/ai/review-guidelines.md`.

## Evolution Principle

The generators replaced a legacy C++ `boxpp_codegen` / `SchemaParser.cpp` (see the
docstring in `tools/model_validator_code_generator.py`). Prefer small, tested
changes that keep the YAML spec contract stable. A change to a generator must keep
the generated code compilable and the runtime library API compatible, because
consumers regenerate on every build. Do not fork a second validation taxonomy or a
second spec dialect without a decision record.
