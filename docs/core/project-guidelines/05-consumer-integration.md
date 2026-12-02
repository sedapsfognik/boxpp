# Consumer Integration

This file describes what a service that uses boxpp can rely on, and how generation
is wired in practice. Root `README.md` "Project Structure" is the canonical layout;
this file adds the contract and the caveats.

## Expected Consumer Layout

```
my_service/
├── boxpp/                 # this repository
├── protocol/
│   ├── CMakeLists.txt     # boxpp_generate_protocol(NAMESPACE my_service)
│   ├── spec/              # YAML specs (the consumer writes these)
│   │   ├── models/
│   │   ├── enums/
│   │   └── service/
│   └── generated/         # generated code (gitignored, produced at build)
│       ├── cpp/…
│       ├── js/…
│       └── qml/…
├── CMakeLists.txt         # add_subdirectory(boxpp) then add_subdirectory(protocol)
└── src/
```

`spec/` and `generated/` mirror each other, language first: for every
`spec/models/**/X.yaml` there is a `generated/cpp/models/**/X.hpp`. Generated code
includes its siblings as `"generated/cpp/…"`, so `GENERATED_DIR` must be a folder
named `generated`. Generated code is a build product, never committed (matches
this repo's own `.gitignore` for `**/generated/`).

## Two Ways To Consume

1. **Core only** — `add_subdirectory(boxpp)` (optionally with
   `-DBOXPP_BUILD_SERVICE=OFF`) then link `boxpp::core`. This gives the runtime
   library only; drive the generators yourself (see below).
2. **Full protocol via `boxpp_generate_protocol()`** — `cmake/BoxppCodegen.cmake`
   (included by the root `CMakeLists.txt`) wraps all generators. A project's
   `protocol/CMakeLists.txt` calls
   `boxpp_generate_protocol(NAMESPACE <ns> [SPEC_DIR <dir>] [GENERATED_DIR <dir>])`,
   which defines `service_protocol_codegen`,
   `service_protocol_{models,enums,settings,client}_codegen`,
   `service_protocol_proto_codegen`, per-service `<ServiceName>_generated_code`
   (OBJECT, links `boxpp::service`) and `service_protocol_validators`. Generated
   enums and C++ clients go into namespace `<ns>`; the protobuf package is
   `<ns>.service`. This path requires the service runtime
   (`BOXPP_BUILD_SERVICE=ON`). `examples/demo_service/protocol/CMakeLists.txt` is
   the worked example.

To wire generation manually, reuse the helper modules:

```cmake
# generate validators for every spec/*.yaml into an output dir
cmake -DSCRIPT=<path>/tools/model_validator_code_generator.py \
      -DSPEC_DIR=<spec_dir> -DOUTPUT_DIR=<out_dir> \
      -P <path>/cmake/GenerateValidators.cmake
```

`core/CMakeLists.txt` (test section) is a minimal worked example: it drives
`model_validator_code_generator.py`, `proto_code_generator.py`, and
`enum_code_generator.py` through `add_custom_command` with correct `DEPENDS`.

## Contract Consumers Depend On

- **Spec dialect** — the model/enum/external/service grammar in
  `03-spec-and-codegen.md`. Additive changes (new optional keys, new types) are
  safe; renaming/removing keys or changing defaults is breaking.
- **Generated shape** — immutable model with `const` getters + validator factory
  with `create()`/`write<T>()` returning `CreateResult`/`WriteResult`. Consumers
  call these; do not change the method names/return types casually.
- **Runtime API** — the `boxpp::` interfaces in `04-runtime-library-and-adapters.md`.
- **Regeneration on build** — because generated code is not committed, a consumer
  build must be able to run the generators (`python3` + `PyYAML`, and `protoc` for
  proto output). A generator that starts requiring a new tool is a consumer-facing
  change.

## Cross-Cutting Consumer Expectations

- Choose the JSON adapter at build time (`BOXPP_USE_RAPIDJSON_ADAPTER`); the
  consumer's request/response code is adapter-agnostic (same `create<Reader>` /
  `write<T>` API).
- If the consumer serializes protobuf, it must build the generated `.pb.cc` and
  provide `protoc` (boxpp forces the Conan `protoc`).
- Header-only validators mean the generated `<Type>Validator.cpp` is empty; the
  consumer still compiles it if its CMake lists per-model `.cpp` files (as the test
  wiring does).
- Generated HTTP clients need an `IHttpTransport` implementation injected by the
  consumer (libcurl-backed `CurlTransport`, or a mock in tests).

## When Consumer Wiring Changes

If you change how generation is invoked, which files are emitted, or the required
external tools, update `03-spec-and-codegen.md`, this file, and root `README.md`,
and check `cmake/BoxppCodegen.cmake` and the service runtime's settings codegen
(`service/CMakeLists.txt`), which wrap the generators. A silent change to emitted
file names or targets breaks every consumer's build.
