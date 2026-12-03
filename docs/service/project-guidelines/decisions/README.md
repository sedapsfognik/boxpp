# Decisions

Durable technical decisions for the boxpp service runtime that outlive a single PR. Add a short
record when a choice would otherwise be re-litigated or is non-obvious from code.

## Format

One file per decision (or append below for tiny ones):

```text
NNNN-short-slug.md
  Context   — what forced the decision
  Decision  — what we chose
  Status    — accepted | superseded by NNNN
  Consequences — what changes for future work
```

## Standing Decisions (captured from current code)

- **`boxpp` namespace + trailing-underscore members** are the house style here (no
  `m_` prefixes). See `10-code-conventions`.
- **`HttpServiceBase` is intentionally in the global namespace** and the `BOXPP_*`
  routing macros are unqualified. Not scheduled for a repo-wide namespace change.
- **Redis is an ordinary dependency** (Conan's `redis-plus-plus`), like every other
  client library. It used to be an opt-out feature (`BOXPP_WITH_REDIS`) because
  its former client, cpp_redis, was not a Conan package; there is no `#ifdef` for it.
- **Generated settings are the settings contract**; the service runtime compiles
  against `service/settings/*.yaml`. Contract changes are treated as versioned,
  potentially breaking changes for every service's settings JSON.
- **Typed `HttpResult` handlers are the current standard**; raw `ResponseWriter`
  handlers remain for backward compatibility only (see `09-anti-patterns`).

## Open / To Confirm

- **Lifecycle drift:** `docs/ServiceStructure.md` vs `service/src/BaseService.cpp` disagree on
  whether `start()` runs the blocking HTTP loop and waits for signals. Code is
  authoritative today; a decision to reconcile (threaded serve vs blocking serve in
  `onInit`) should be recorded here when made.
- **No committed `.clang-format`:** the `boxpp_service_format` target runs
  `clang-format -style=file`, but no config is committed in this repository, so
  formatting resolves an ancestor config or the tool default. Committing a
  `.clang-format` for determinism is an open, reasonable improvement.
