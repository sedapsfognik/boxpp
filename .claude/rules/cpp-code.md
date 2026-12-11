---
paths:
  - "**/*.cpp"
  - "**/*.hpp"
  - "**/*.h"
  - "tools/boxpp_codegen/**"
---

# C++ code (hand-written and generated)

The owner's rules for every C++ file in the repository, the framework, the examples and the
code the generators emit. They are decided; don't propose the alternatives again.

## Integers have a size you can read

- **Only fixed-width integers**: `std::int8_t` … `std::int64_t`, `std::uint8_t` … `std::uint64_t`.
  No `int`, `unsigned`, `short`, `long`, `long long`, `std::size_t`, `ssize_t` or `std::ptrdiff_t`
  in our code. Sizes, counts and indices are `std::uint64_t` (or a narrower fixed type when the
  range is known); a `container.size()` result goes straight into one.
- `bool` is a bool and `char` is a character, never a number.
- Where an external API's signature demands a naked type (`int main(int argc, char** argv)`, a
  third-party virtual or callback, a C API), use it at that boundary only and convert to a
  fixed-width type right there.
- Generators emit fixed-width types too (an enum's underlying type is already the smallest
  fixed-width type that holds its values).

## Names

- camelCase functions, methods, variables and parameters; PascalCase classes, structs,
  enums, aliases and template parameters; a trailing `_` on data members (static ones too);
  UPPER_CASE macros; lower_case namespaces. No snake_case. Runtime helpers live in
  `boxpp::` (`boxpp::injectDebugData`), not as `boxpp_*` globals.
- `.clang-tidy` (`readability-identifier-naming`) checks it, as errors:
  `tools/boxpp-tidy <build dir>` (configured with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON
  -DBOXPP_PRECOMPILE_HEADERS=OFF`), or `docker build --target tidy` with either Dockerfile.
  Run it before a commit that adds or renames a name.
- Allowed by the config, and only these: a library's own names we must mirror or meet
  (`using json = nlohmann::json`, a trait's `::type`, sqlpp11's `_apply` / `_alias_t` /
  `_literal` / `is_null`), and the macros that paste a kind (`BOXPP_PASS_body`). A
  forward declaration of a library's name (`namespace Pistache::Rest`, `class logger`) gets
  `// NOLINT(readability-identifier-naming): <whose name>`.
- Generated code is not checked: its names follow the spec's fields (`update_id()`).

## const, initialised in one statement

- **Every variable that is not changed afterwards is `const`** (or `constexpr`), parameters taken
  by value included where the body doesn't reassign them.
- **Initialise in the declaration, in one statement.** No declare-then-assign, no
  `T x; x.a = …; x.b = …;`: build the object in one expression.
  - C++20 code (services, examples, the ledger): designated initialisers,
    with a trailing comma, one member per line (see "Formatting" below)
  - C++17 code (`core/`): brace initialisation in member order, or a factory function.
  - A value chosen by a condition is a ternary or an immediately-invoked lambda, not a mutable
    variable assigned in branches.
- Mutable state is the exception and must be obvious: an accumulator in a loop, a builder that is
  filled and then returned, an output being assembled. Even then, initialise it in its declaration.

## Formatting is clang-format's

- `.clang-format` at the repository root is the style (clang-format 21). Run `tools/boxpp-format`
  before every commit; `.githooks/pre-push` refuses a push that isn't formatted
  (`git config core.hooksPath .githooks` once per clone). Never format generated code.
- **A designated initialiser with more than one member ends with a trailing comma**, so
  clang-format puts each member on its own line:
  ```cpp
  const Unit unit{
    .moneyType = MoneyType::RealMoney,
    .currency  = Currency::EUR,
  };
  ```
- Every `if`, `else`, `for` and `while` body is a braced block, one line or not (`InsertBraces`
  adds the braces).
- No `// clang-format off/on`: the handler macros (`BOXPP_HTTP`, `BOXPP_RMQ`, …) are declared in
  `.clang-format` (`Macros`), so a handler formats like any function. A new macro goes there too.

## Enums come from the spec

- **The YAML enum (`spec/enums/*.yaml`) is the only definition.** Code uses the generated
  `enum class` and its `toInt` / `fromInt` / `toStringStd`. No hand-written `enum`, no numeric
  constants standing for enum values, no `using X = std::uint32_t` where the spec has an enum, and
  no code that generates YAML from C++ or a test that keeps the two in sync.
- A new kind of value (an account type, a template, a result) is a new YAML value first; the
  code follows.
- Raw numbers become enums at the boundary (`fromInt`, which returns `std::nullopt` for an unknown
  value): the database row, the wire, the C API. Inside, only the enum travels.

## Errors are values

- The framework's model (`core-runtime.md`, "Error model") applies to all our code, the examples'
  libraries included: functions return `std::optional<std::string>`, a result struct with
  `error` / `ok()`, or an outcome enum; they don't throw.
- A third-party library that throws (sqlpp11, protobuf, Pistache, nlohmann) is caught at the
  adapter or storage boundary, the one place that calls it, and turned into a value there.
- No `try`/`catch` as control flow anywhere else.
