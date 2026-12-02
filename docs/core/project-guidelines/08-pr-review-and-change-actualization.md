# PR Review And Change Actualization

## Project Review Checklist

- **Contract stability** — spec dialect, generated code shape, and `boxpp::`
  runtime API changes are called out explicitly and justified (they are
  consumer-facing).
- **Library stays `noexcept`** — no new `throw` in reader/writer/validator paths;
  errors returned as values.
- **Generated ↔ runtime lockstep** — a generator change that emits a new construct
  has matching runtime support and a `core/tests/spec/` fixture + test.
- **Both JSON adapters build** — adapter-touching changes verified with nlohmann
  and RapidJSON.
- **No committed generated code** — nothing under `**/generated/`, no `*.pb.*` /
  `*.proto` added to git.
- **Optional deps guarded** — libcurl code behind `BOXPP_HAS_CURL_TRANSPORT`;
  protobuf `protoc` availability assumed only where needed.
- **Formatting** — clang-format clean (mind the missing `.clang-format`; see
  `10-code-conventions-and-idioms.md`).
- **Tests cover the blast radius** (see `07-testing-and-verification.md`) or
  residual risk stated.
- **Docs updated** — root `README.md` and this package when the dialect/API/shape
  change.
- **No secrets** — none exist; none introduced.

## Actualization Matrix

| If code changes... | Update... |
| --- | --- |
| runtime interfaces, adapters, registry, client | `04-runtime-library-and-adapters.md`, root `README.md` API sections |
| YAML spec dialect, a generator, emitted files | `03-spec-and-codegen.md`, root `README.md`, `05-consumer-integration.md` |
| how consumers wire/invoke generation | `05-consumer-integration.md` |
| CMake options, Conan deps, build flow | `02-build-and-dependencies.md` |
| error model / fail-fast behavior | `06-failure-handling-and-observability.md` |
| tests, fixtures, verification | `07-testing-and-verification.md` |
| layout, new module or generator | `01-project-map.md` |
| naming / idioms / formatting | `10-code-conventions-and-idioms.md` |
| harmful patterns / transitions | `09-anti-patterns-and-transition-guidance.md` |
| repeated review lessons | this file + `docs/core/ai/review-guidelines.md` |
| agent entrypoints | `agent-entrypoints/` (+ root `AGENTS.md` when activated text changes) |

## Severity Hints

| Severity | Examples |
| --- | --- |
| High | Breaking spec dialect or generated shape without note; runtime API break; `throw` added to a `noexcept` path; committing generated code; duplicate-registration throw removed |
| Medium | Only one JSON adapter verified for an adapter change; new required build tool without doc/consumer note; generator emits code that fails to compile |
| Low | Missing test fixture for a minor generator tweak; README/code drift on a detail; self-evident comments; formatting nits |

## Decision Records

Use `decisions/` for choices not yet fully encoded in code (a new spec construct
policy, a second output language, deprecating a generator). Template in
`decisions/README.md`.
