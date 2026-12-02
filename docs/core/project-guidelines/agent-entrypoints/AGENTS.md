# AGENTS.md — boxpp core

Start with these project-local docs before changing code:

- `docs/core/project-guidelines/README.md`
- `docs/core/project-guidelines/01-project-map.md`
- `docs/core/project-guidelines/03-spec-and-codegen.md` (codegen work)
- `docs/core/project-guidelines/04-runtime-library-and-adapters.md` (library work)
- `docs/core/project-guidelines/05-consumer-integration.md`
- `docs/core/project-guidelines/10-code-conventions-and-idioms.md`
- `docs/core/ai/review-guidelines.md` for review work
- Root `README.md` for the philosophy and full public API tour

Project rules:

- boxpp is a **runtime C++ library** *and* a **YAML→code generator**. The spec
  dialect, the generated code shape, and the `boxpp::` runtime API are the public
  contract — change them deliberately and document them.
- The library is `noexcept` and no-throw at the field/object boundary; return
  errors as `std::optional<std::string>`, never throw (the one exception is the
  deliberate duplicate-adapter-registration throw).
- Never commit generated code: `**/generated/`, `*.pb.*`, `*.proto` stay ignored.
- A generator change needs a `core/tests/spec/` fixture and a test that compiles/
  exercises the emitted code.
- Verify adapter-touching changes with **both** JSON adapters
  (`BOXPP_USE_RAPIDJSON_ADAPTER` off and on).
- Guard libcurl code with `BOXPP_HAS_CURL_TRANSPORT`; generated clients depend on
  `IHttpTransport`, not libcurl directly.
- Follow the observed 2-space Allman style; note that no `.clang-format` is
  committed, so standalone formatting is not reproducible.
- For every non-doc change, define blast radius and cover regressions inside it.
- Update project guidelines + root `README.md` when the dialect, generated shape,
  runtime API, build, tests, or review rules change.

Cursor rules under `docs/core/project-guidelines/agent-entrypoints/cursor-rules/` are
passive templates — do not install into `.cursor/rules/` unless the user asks.
