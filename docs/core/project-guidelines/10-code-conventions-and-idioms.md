# Code Conventions And Idioms

Source of truth is current code. There is no committed `.clang-format` yet, so the
observed style below is the de facto standard — follow it until a config is added.

## C++ Style (observed)

| Topic | Convention | Example |
| --- | --- | --- |
| Header guard | `#pragma once` | every `core/include/boxpp/**/*.hpp` |
| Namespace | single `boxpp`, closed with `// namespace boxpp` | `core/include/boxpp/model/model.hpp` |
| Brace style | Allman (brace on next line) for namespace/class/function | `namespace boxpp\n{` |
| Indent | 2 spaces | throughout `core/include/boxpp/`, `core/src/` |
| Types | PascalCase | `NlohmannJsonReader`, `FieldValidatorBase`, `AdapterRegistry` |
| Interfaces | `I`-prefixed abstract classes | `IModel`, `IDataReader`, `IModelValidator`, `IFieldValidator`, `IObjectValidator`, `IHttpTransport` |
| Methods / functions | camelCase | `getStringField`, `createReader`, `registerJsonWriter` |
| Data members | trailing underscore, camelCase | `fieldName_`, `isOptional_`, `stringReaders_` |
| Smart-ptr aliases | `Ptr` / `CPtr` = `shared_ptr<[const] T>` | `core/include/boxpp/model/model.hpp` |
| Enumerations | `enum class` | generated enums |
| Error channel | `std::optional<std::string>` returned, `noexcept` | `IFieldValidator::validate` |
| File names | snake_case `.hpp`/`.cpp`; directories snake_case | `nlohmann_reader.hpp`, `adapters/pistache/` |

### Include Style

- Public headers reference the include root with angle brackets:
  `#include <boxpp/adapters/data_reader.hpp>` (`core/include/boxpp/boxpp.hpp`,
  `core/include/boxpp/model/model_validator.hpp`).
- A header may use quotes for a sibling in the same directory:
  `#include "data_reader.hpp"` (`core/include/boxpp/adapters/adapter_registry.hpp`).
- Keep new code consistent with the surrounding file; prefer angle-bracket
  include-root paths for cross-directory includes.

### Comments

- Doxygen `@brief` / `@param` on public interfaces (`model.hpp`,
  `model_validator.hpp`, `http_transport.hpp`).
- Short intent comments elsewhere; no ticket numbers in code.
- Do not add self-evident comments. Explain *why*, not *what*.

## Python Generator Style (observed)

| Topic | Convention |
| --- | --- |
| Shebang + module docstring | `#!/usr/bin/env python3` then a triple-quoted usage docstring (every `tools/*.py`) |
| Version marker | `__version__ = "1.0"` |
| CLI | plain `sys.argv` parsing + a `main(argv)` returning an int; `raise SystemExit(main(sys.argv))` |
| Data modeling | `@dataclass` (`FieldConstraint`, `TypeDefinition`, `ExternalTypeInfo`, …) |
| Private helpers | leading underscore (`_parse_yaml_property`, `_generate_header`, `_run_clang_format`) |
| YAML | `PyYAML` in most generators; **hand-written subset parser** in `model_validator_code_generator.py` (mirrors legacy `SchemaParser.cpp`) |
| Formatting output | call `clang-format -i` best-effort, ignore failure |
| Type hints | used throughout (`from __future__ import annotations`) |

Keep generators dependency-light and runnable as standalone scripts (CMake and
consumers invoke them via `python3 <tool> <args>`).

## Formatting Workflow

```bash
cmake --build build --target boxpp_core_format   # runs clang-format -i -style=file
```

`boxpp_core_format` is an `ALL` target, so a full build formats sources in place. It
covers library sources, public headers, hand-written tests, and generated
validator/enum headers (protobuf `*.pb.*` are explicitly excluded).

**Caveat:** `-style=file` requires a `.clang-format`, but none is committed in this
repo. Standalone builds therefore fall back to an ambient/parent config or
clang-format's default, which does **not** match the observed 2-space Allman style.
Treat committing a matching `.clang-format` as the fix (see
`09-anti-patterns-and-transition-guidance.md`); until then, match the existing
style manually.

## Things To Keep In Mind

- Members use a trailing underscore (no `m_` prefix) and live in the flat `boxpp`
  namespace.
- boxpp core has no logging layer at all; errors are returned as values.
- boxpp *is* the codegen; its own YAML dialect is the contract — do not bolt on
  another model/client generator.
