# Guideline Model

Project guidelines describe technical reality. Process guidelines describe how a
team organizes work. This package is project-specific and must remain useful even
when broader process rules change.

## Scope

These docs cover:

- the split between the runtime library (`core/include/boxpp/`, `core/src/`) and the codegen
  toolchain (`tools/`, `cmake/`);
- the YAML spec language (models, enums, external types, services) and the exact
  files each generator emits;
- build/dependency wiring (CMake options, Conan packages, compile-time adapter
  selection);
- how consumer services invoke generation and link the library;
- the reader/writer/validator/adapter-registry runtime contract and its
  `noexcept`, error-returning discipline;
- testing, verification, and review expectations;
- code conventions and pattern-evolution history.

These docs do **not** define issue-tracker workflow, team handoff, or the internal design
of the service runtime (`service/`, documented in `docs/service/`) — only the
integration contract with it.

## Self-Sufficiency Rule

Every rule needed to develop this project should live in this repository. The root
`README.md` is the authoritative API/philosophy tour; this package points into it
and into the code rather than duplicating it. When outside decisions land, update
the relevant guideline and, when history matters, add a record under
`docs/core/project-guidelines/decisions/`.

## Development Stance

- Preserve the public contract: the YAML spec dialect, the generated code shape
  (immutable model + validator factory), and the `boxpp::` runtime API are what
  consumers depend on. Change them deliberately, not incidentally.
- Treat the library as **`noexcept`, no-throw at the field/object boundary**:
  errors are returned as `std::optional<std::string>`, not thrown (root
  `README.md` "What we want": "No exceptions"; `core/include/boxpp/validators/field_validator.hpp`). The
  one deliberate exception is duplicate adapter registration at static-init time
  (`core/include/boxpp/adapters/adapter_registry.hpp`).
- Keep generated output compilable and formatted; consumers regenerate on build.
- Keep the runtime library and the generators in lockstep: if a generator emits a
  new construct, the runtime headers must support it, and a test spec must cover
  it.
- Keep diffs focused. Avoid broad renames across `core/include/boxpp/`/`core/src/`/`tools/` in
  unrelated feature work.

## Agent Behavior

Agents working in this repo should:

- read the relevant guideline files before editing;
- inspect current code before inferring behavior; if only the root `README.md`
  describes a feature, verify it exists in `tools/` / `core/include/boxpp/` and say so if it
  does not;
- run configure/build with Conan before claiming build or codegen facts (the
  generated `core/tests/generated/` tree does not exist until a build runs);
- when changing a generator, regenerate and rebuild `boxpp_core_tests` and confirm the
  emitted code still compiles and passes;
- name the changed blast radius (library API? spec dialect? a single generator?
  consumer wiring?) and choose verification from that radius;
- update docs when behavior, spec dialect, generated shape, config, tests, or
  review rules change;
- leave Cursor rules under `agent-entrypoints/cursor-rules/` unless the user asks
  to install them into `.cursor/rules/`.
