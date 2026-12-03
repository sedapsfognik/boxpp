# AI Review Guidelines

Compact entrypoint for AI-powered reviews of the boxpp service runtime (`service/`).
Core/codegen reviews use `docs/core/ai/review-guidelines.md`. Load the deeper
`docs/service/project-guidelines/` file for the changed area.

## First Pass

- `docs/service/project-guidelines/README.md`
- `01-project-map.md`
- `03-public-api-and-lifecycle.md` (almost every change touches this contract)
- `04-settings-and-codegen.md` (any settings/YAML/codegen-wiring change)
- `05-routing-and-serialization.md` (any `HttpRoutes.hpp`/auth/serialization change)
- `06-failure-handling-and-observability.md`
- `08-pr-review-and-change-actualization.md`
- `09-anti-patterns-and-transition-guidance.md`
- `10-code-conventions-and-idioms.md`

## Review Priorities

1. **Foundation blast radius.** This is a shared library; weigh downstream breakage
   (every service + `examples/demo_service` + tests) first.
2. Public API / ABI stability (signatures, virtuals, `HttpResult` deleted ops).
3. Settings contract compatibility (`service/settings/*.yaml`).
4. Codegen coupling intact; no hand-edited `generated/`.
5. Redis `#ifdef` discipline (ON and OFF both build).
6. Failure honesty (no "logged-and-returned-success", no null client accessors).
7. Secrets/logging hygiene.
8. Routing invariants (public macros only; auth→validate→time→handle→send order).
9. Project fit: C++20 / CMake / Conan / boxpp-shaped; `boxpp::` + trailing-underscore
   style.

## Common Findings

- A resource accessed by string name where a generated accessor exists, a resource
  not declared in the spec's `resources:`, or a runtime "is it configured?" fallback
  (every declared resource is required).
- Docs/PR claim `start()` blocks/serves/waits-for-signals per `docs/ServiceStructure.md`,
  contradicting `service/src/BaseService.cpp`.
- Redis code added outside `#ifdef BOXPP_WITH_REDIS`; OFF build breaks.
- Settings field renamed/removed without treating it as a breaking change for every consumer.
- Hand-edited generated files or committed `generated/`.
- Internal route macros used directly, or data members added to route helpers, or
  `HttpResult` made copy/movable.
- Startup path that logs an error but returns success.
- Secrets/full payloads logged; JWT key / API key / DB password in logs or docs.
- New ad-hoc logger instead of the registered spdlog default.
- Second `ServiceLifecycle` constructed (signal-routing singleton clobbered).
- `MysqlConnectionGuard` leaked → pool deadlock.
- Settings-header claims made without a configured build (the `settings/*.hpp`
  headers are generated into the build tree).

## Wisdom

- There are two live migrations: raw→typed handlers and flat→nested service spec
  layout. Both sides compile; follow the current side.
- The settings YAML is a versioned interface — treat renames/removals/retypes as
  breaking changes with an expand-then-contract plan.
- JWT validation here checks signature + `exp` only (hand-rolled); broadening it is a
  security decision, not a tidy-up.
- `service/tests/E2E_TEST_PLAN.md` is a plan; there is no committed service-runtime
  test suite.

## Severity

- **High:** public API/ABI break without coordination; settings-contract break;
  secret leak; broken Redis-OFF build; null client-accessor path; auth bypass in a
  route-macro change; hand-edited generated code that diverges from spec.
- **Medium:** `docs/ServiceStructure.md`-vs-code drift asserted as fact; settings/YAML
  skew; internal-macro misuse; missing consumer compile verification; logging
  non-secret regressions.
- **Low:** comment noise; include-order nits; style deviations resolved by
  clang-format.

## Maintenance

After substantive reviews, add durable lessons here as patterns. If a lesson changes
general project behavior, update the matching `docs/service/project-guidelines/` file too.
