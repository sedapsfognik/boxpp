# CLAUDE.md — boxpp service runtime

The boxpp service runtime (`service/`, `boxpp::service`) is the shared C++ service
foundation of boxpp. Treat it as a library with a large blast radius: every service
built on boxpp depends on its public API, lifecycle, and settings contract.

Use these project-local docs as entrypoints:

- `docs/service/project-guidelines/README.md`
- `docs/service/project-guidelines/01-project-map.md`
- `docs/service/project-guidelines/03-public-api-and-lifecycle.md`
- `docs/service/project-guidelines/04-settings-and-codegen.md`
- `docs/service/project-guidelines/05-routing-and-serialization.md`
- `docs/service/project-guidelines/07-testing-and-verification.md`
- `docs/service/ai/review-guidelines.md`

Core expectations:

- Current source (`service/include/boxpp/service/`, `service/src/`, CMake,
  conanfile) is the primary fact; `docs/ServiceStructure.md` is design context and
  drifts from code on lifecycle.
- Configure and build before settings/codegen claims; `settings/*.hpp` are
  generated from `service/settings/*.yaml` into the build tree.
- Keep changes small and backward-compatible with C++20 / CMake / Conan / boxpp
  patterns; a settings-contract change is a breaking change for every consumer.
- Preserve the public API: `HttpResult` deleted copy/move, stateless route
  helpers, `BOXPP_GET`/`BOXPP_POST` as the only entrypoints, Redis behind `#ifdef`.
- Never use an unconfigured client accessor; never log secrets or full
  payloads; never hand-edit generated code.
- Update project guidelines and the AI review guide when durable knowledge changes.

If dependencies or infra block verification, report the exact command not run and
the residual risk.
