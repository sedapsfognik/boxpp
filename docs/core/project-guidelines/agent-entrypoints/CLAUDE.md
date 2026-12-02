# CLAUDE.md — boxpp core

Use these project-local docs as entrypoints:

- `docs/core/project-guidelines/README.md`
- `docs/core/project-guidelines/01-project-map.md`
- `docs/core/project-guidelines/03-spec-and-codegen.md`
- `docs/core/project-guidelines/04-runtime-library-and-adapters.md`
- `docs/core/project-guidelines/07-testing-and-verification.md`
- `docs/core/ai/review-guidelines.md`
- Root `README.md`

Core expectations:

- Current headers/sources under `core/include/boxpp/`, `core/src/`, the generators in `tools/`,
  `core/CMakeLists.txt`, and `core/tests/` are the primary facts; root `README.md` is the
  authoritative API/philosophy tour. Trust code when they disagree, and fix the
  README.
- boxpp is both a library and a codegen tool. Keep the YAML spec dialect, the
  generated model+validator shape, and the `boxpp::` runtime API compatible;
  consumers regenerate on every build.
- Keep the library `noexcept` / error-as-value. Keep models immutable and
  validator-constructed.
- A generator change requires a `core/tests/spec/` fixture and a test; verify adapter
  changes with both nlohmann and RapidJSON.
- Never commit generated output; do not depend on clang-format having run
  (skipped when absent, and no `.clang-format` is committed).

If Conan, `protoc`, libcurl, or a JSON package blocks verification, report the
exact command not run and the residual risk.
