# PR Review And Change Actualization

## Review Checklist

Run the diff against this list, high-risk items first:

1. **Blast radius named.** Does the PR say which consumers could break (services,
   `examples/demo_service`, tests)? Foundation changes without a stated blast radius are
   suspect.
2. **Public API / ABI stability.** New public symbols are fine; changed signatures,
   removed accessors, altered virtual sets, or changes to `HttpResult`'s deleted
   copy/move break consumers. Justified and coordinated?
3. **Settings contract.** Any `service/settings/*.yaml` change classified
   correctly (additive vs breaking)? Are consumer settings JSON updates (including
   `examples/demo_service/config/` and `examples/demo_service/docker/`) accounted
   for?
4. **Codegen coupling intact.** Did a settings/model change regenerate correctly? No
   hand-edited `generated/` files. `boxpp_service_settings` still free of a
   dependency on `boxpp_service`.
5. **Redis toggle.** Redis-touching code stays inside `#ifdef
   BOXPP_WITH_REDIS`; the OFF build still compiles.
6. **Failure honesty.** No startup path that logs an error but returns success; no
   client accessor used without its settings block present; no swallowed exceptions.
7. **Secrets.** No keys/passwords/full payloads in code, logs, or docs. Startup
   logging stays non-secret.
8. **Routing invariants.** Auth → validate → time → handle → send order preserved;
   `BOXPP_GET`/`BOXPP_POST` remain the only public entrypoints; no data members added
   to route helpers.
9. **Formatting.** `clang-format` clean; `generated/` never formatted.
10. **Docs actualized.** Durable changes update the matching guideline (and
    `docs/ServiceStructure.md` where it overlaps).

## Actualization Matrix

When a change alters durable reality, update the owning file **in the same PR**:

| Change type | Update |
| --- | --- |
| Lifecycle, owned clients, `BaseService`/`HttpServiceBase`/`ServiceLifecycle` API | `03-public-api-and-lifecycle.md` (and `docs/ServiceStructure.md`) |
| Settings YAML, codegen wiring | `04-settings-and-codegen.md` |
| Routing macros, validation, auth, serialization | `05-routing-and-serialization.md` |
| Build targets, dependencies, Redis option | `02-build-and-runtime.md` |
| Layout, new headers/sources, ownership | `01-project-map.md` |
| Error/logging/crash/observability behavior | `06-failure-handling-and-observability.md` |
| Test approach, added test targets | `07-testing-and-verification.md` (and `service/tests/E2E_TEST_PLAN.md`) |
| Naming/idiom decisions | `10-code-conventions-and-idioms.md` |
| A new harmful pattern seen in review | `09-anti-patterns-and-transition-guidance.md` |
| Durable review lesson | `docs/service/ai/review-guidelines.md` |
| Entry behavior for agents | `agent-entrypoints/` + root `AGENTS.md` |

If a change needs no doc update, state why in the PR description.

## Consumer Discipline

A service-runtime change frequently implies follow-up in the codegen wiring
(`cmake/BoxppCodegen.cmake`, `tools/`) and in every consumer. Do not merge a
breaking change without a plan for consumers. When the settings contract changes,
treat it as a versioned, breaking change for every service's settings JSON.
