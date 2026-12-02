# Guideline Model

Project guidelines describe technical reality. Process guidelines describe how a
team organizes work. This package is project-specific and must remain useful even
when broader process rules change.

## Scope

These docs cover:

- the public C++ API surface exposed under `service/include/boxpp/service/` (the `boxpp` namespace plus
  `HttpServiceBase` and the `BOXPP_*` routing macros);
- the service lifecycle (`BaseService`, `ServiceLifecycle`, `HttpServiceBase`);
- infrastructure clients (`MysqlClient` + `MysqlConnectionGuard`, `RmqClient`,
  optional `RedisClient`, `Logger`, `CrashHandler`);
- the settings model and the coupling to boxpp code generation
  (`service/settings/`, `cmake/BoxppCodegen.cmake`);
- request routing, validation, authorization, and JSON/protobuf serialization;
- build system (CMake + Conan), targets, and the `BOXPP_WITH_REDIS` option;
- failure handling, logging, and observability hooks;
- testing and verification expectations;
- code conventions and review patterns for changing a foundation library safely.

These docs do not define issue-tracker workflow, team handoff, or the internals of boxpp
core and its generators (only the integration contract with them; see
`docs/core/`).

## Self-Sufficiency Rule

Every rule needed to develop this library should live in this repository. Capture
outside decisions by updating the relevant guideline and, when history matters,
adding a record under `docs/service/project-guidelines/decisions/`.

`docs/ServiceStructure.md` and `service/tests/E2E_TEST_PLAN.md` remain valid design references.
Prefer updating them **and** this package when behavior changes; do not let them
diverge silently. Where `docs/ServiceStructure.md` already disagrees with code, this
package flags the drift and code wins.

## Development Stance

- **This is a foundation, not a leaf.** Every public symbol may have multiple
  downstream consumers (server, other microservices, tests). Preserve current
  behavior and API/ABI shape before refactoring.
- Treat the settings YAML contract (`service/settings/`) as a versioned interface.
  Adding an optional block is safe; renaming/removing a field is a breaking change
  for every service's settings JSON.
- Treat JWT/API keys, DB/Redis/RabbitMQ passwords, and full request/response bodies
  as sensitive. Never log them; never commit them.
- Keep the library transport- and product-agnostic. Domain/product logic lives in
  the consuming service, not here.
- Keep diffs focused. Avoid broad rewrites of the routing macros or CMake wiring in
  unrelated feature work.

## Agent Behavior

Agents working in this repo should:

- read the relevant guideline files before editing;
- inspect current code (`service/include/boxpp/service/`, `service/src/`) before inferring behavior; if only
  `docs/ServiceStructure.md` describes a behavior, verify it in code and say so;
- configure and build before claiming build, settings, or codegen facts — the
  `settings/*.hpp` headers do not exist until CMake has generated them into the
  build tree;
- name the changed blast radius (which consumers could break) and choose
  verification from that radius;
- run `clang-format` (the `boxpp_service_format` target / `.clang-format`) on
  hand-written sources before handoff;
- update docs when behavior, the public API, the settings contract, codegen wiring,
  tests, or review rules change;
- leave Cursor rules under `agent-entrypoints/cursor-rules/` unless the user asks to
  install them into `.cursor/rules/`.
