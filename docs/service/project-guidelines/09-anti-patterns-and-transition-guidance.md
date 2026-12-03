# Anti-Patterns And Transition Guidance

Foundation-library-specific traps. Prefer the transition over the anti-pattern; do
not force repo-wide rewrites.

| Anti-pattern | Why harmful | Transition |
| --- | --- | --- |
| A resource used by a string name (`getRedis("cahce")`) or made "optional" (checked at runtime, fallback when absent) | A typo throws at runtime; an optional cache/DB hides a misconfiguration | Declare it in the spec's `resources:` and use the generated accessor (`cacheRedis()`); every declared resource is required, `start()` refuses missing ones |
| Trusting `docs/ServiceStructure.md` over code for lifecycle | Its `start()`-runs-server/waits-for-signals prose does not match `BaseService::start()` | Verify against `service/src/BaseService.cpp` + `HttpService.hpp`; fix drift deliberately and update both docs |
| Adding Redis code outside `#ifdef BOXPP_WITH_REDIS` | Breaks consumers that force Redis OFF | Guard every Redis include/member/accessor; build the OFF config before handoff |
| Hand-editing files under `generated/` or `*.pb.*` | Overwritten on next configure; diverges from the spec | Edit the YAML spec or the generator in `tools/`, then regenerate |
| Renaming/removing a settings field in a "cleanup" | Breaks every consumer's settings JSON | Treat as a breaking contract change; call it out and coordinate consumers; prefer additive optional fields |
| Making `HttpResult` copyable/movable or adding members to route helpers | Routing macros rely on the deleted ops and empty-derived `reinterpret_cast` | Keep `HttpResult` non-copy/non-move; keep route helpers stateless |
| Calling internal route macros (`BOXPP_POST_3`, `BOXPP_GET_T1`, …) directly in endpoint files | Bypasses the arg-count/token dispatch; brittle to macro refactors | Use only `BOXPP_GET` / `BOXPP_POST` / `BOXPP_GET_WITH_PATH` |
| Reordering auth/validate/timing/send inside a macro | Silent authz bypass or lost timing/debug_data | Preserve the fixed order: auth → validate → time → handle → send |
| Creating ad-hoc spdlog loggers | Bypasses the registered default; inconsistent files | Log via `spdlog::info/warn/error`; the `Logger` is already the default |
| Logging settings/payloads for "debugging" | Leaks JWT/API keys, DB/RabbitMQ passwords, PII | Log identifiers and non-secret fields only, matching `start()`'s pattern |
| Constructing a second `ServiceLifecycle` | Static singleton means signal routing silently rebinds to the last instance | One lifecycle per process (owned by `BaseService`) |
| Leaking a `MysqlConnectionGuard` (detaching the connection) | Pool exhaustion → `acquireConnection()` deadlocks other requests | Let the guard release on scope exit; never hold connections across requests |
| Broadening JWT validation ad hoc (alg/iss/aud) inside a service | Security-sensitive; inconsistent across services | Change `JwtAuthorization.hpp` deliberately as a service-runtime security update with review |

## Pattern-Evolution Families (current direction, don't churn)

Two intentional migrations are in progress; both directions coexist and both
compile — follow the **current** side for new work, leave legacy alone:

| Family | Legacy / minority | Current standard |
| --- | --- | --- |
| Endpoint handlers | Raw `ResponseWriter` handlers (`response` token, `BOXPP_GET_0`/`BOXPP_POST_RAW_2`) and the old composable POST macros kept "for backward compatibility" | Typed handlers returning `boxpp::HttpResult<T>` (`BOXPP_GET`/`BOXPP_POST`) with auth+validation+timing injected |
| Service spec layout | Flat `spec/service/<Name>.yaml` | Nested `spec/service/<service_name>/<Name>.yaml` (with service-local models/settings as siblings) |

These are genuine evolution, not accidental inconsistency. Do not "unify" them as a
drive-by; migrate only when you are already changing that endpoint/spec for a real
reason.
