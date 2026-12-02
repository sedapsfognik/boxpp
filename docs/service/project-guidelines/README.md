# boxpp Service Runtime Project Guidelines

This package describes how the boxpp service runtime (`service/`, CMake target
`boxpp_service` / alias `boxpp::service`) is built, extended, and reviewed. It is
the project-specific technical entrypoint for humans and AI agents working on it.

The service runtime is the **shared C++ service foundation** of boxpp:
lifecycle, HTTP (Pistache), WebSocket, RabbitMQ (AMQP-CPP), optional Redis,
MySQL/sqlpp11 pooling, Telegram bot, chron scheduler, routing macros, auth,
logging, crash handling, and the settings models generated from
`service/settings/*.yaml`. Concrete services (for example
`examples/demo_service/`) link it and build a thin product layer on top.

The package is self-sufficient: it covers the public API surface, the service
lifecycle, the settings model, the codegen coupling, and the conventions needed to
change this library without breaking its many downstream consumers.

## What This Package Is

- Project reality: a C++20 header-and-source library built with CMake + Conan,
  linked as the `boxpp_service` OBJECT target, with its settings models generated
  from `service/settings/*.yaml` inside the build tree.
- Navigation layer: short files that tell an agent where to look before changing an
  area (public API, routing, settings, codegen, build).
- Installable agent templates: passive `AGENTS.md`, `CLAUDE.md`, and Cursor rules
  under `agent-entrypoints/` (Cursor rules are **not** auto-installed).
- Actualization contract: when code changes technical reality, update the matching
  guideline in the same task.

## What This Package Is Not

- It is not team process (issue tracking, chat handoff, commit policy).
- It is not the documentation for boxpp core (models, validators, adapters, the
  generators) — that lives in `docs/core/`. This package documents the
  **coupling** only, from the service runtime's point of view.
- It is not a place for JWT keys, API keys, DB/RabbitMQ passwords, or production
  payloads.
- `docs/ServiceStructure.md` is a useful design overview but is **not** the
  source of truth where it disagrees with code — see the drift notes in
  `03-public-api-and-lifecycle.md`.

## Source Priority

1. Current code (`service/include/boxpp/service/`, `service/src/`,
   `service/CMakeLists.txt`, `conanfile.txt`) wins for **current** behavior.
2. `service/settings/*.yaml` and the generated `settings/*.hpp` win for the
   **settings contract**.
3. `docs/ServiceStructure.md` and `examples/demo_service/` describe **intended**
   usage patterns; trust them for shape, verify runtime claims against code.
4. This package explains the project model and must be updated when the above
   change.

## Reading Order

1. `00-guideline-model.md`
2. `01-project-map.md`
3. `02-build-and-runtime.md`
4. `03-public-api-and-lifecycle.md`
5. `04-settings-and-codegen.md`
6. `05-routing-and-serialization.md`
7. `06-failure-handling-and-observability.md`
8. `07-testing-and-verification.md`
9. `08-pr-review-and-change-actualization.md`
10. `09-anti-patterns-and-transition-guidance.md`
11. `10-code-conventions-and-idioms.md`

For AI reviews: `docs/service/ai/review-guidelines.md`.

## Evolution Principle

This is a foundation library: a small change here can ripple across every service.
Prefer small, tested, backward-compatible changes. When you must break the public
API or the settings contract, treat it as a versioned, breaking change and say so
explicitly. Do not rewrite
working primitives (routing macros, pooling, lifecycle) for style alone.
