---
paths:
  - "**/*.cpp"
  - "**/*.hpp"
  - "**/*.tpp"
  - "tools/boxpp_codegen/**"
---

# C++ code (hand-written and generated)

The owner's rules for every C++ file in the repository, the framework, the examples and the
code the generators emit. They are decided; don't propose the alternatives again.

## Files: one thing each, the interface apart from the code

- **One file holds one thing**: one class or struct, or one enum, or one set of free functions on
  one subject. Never two of them together: no struct beside the class that returns it, no enum
  beside a class, no helper class beside functions. What is part of a class's own interface stays
  inside the class (a nested `Fields` struct, a `Ptr` alias).
- **An alias has no file of its own** (decided 2026-12-16): a `using X = …` goes in the header of the
  type it names, or of the class or functions that use it (`Planner` in `JournalEntrySpec.hpp`, `TgMenu` in
  `TgBotClient.hpp`); a test's typed-test list in that test's `.cpp`.
- **The file is named after what it holds**, exactly, in PascalCase: `Catalog.hpp` / `Catalog.cpp`
  for `class Catalog`, `DataReader.hpp` for `class DataReader`. A set of functions is named after
  its subject: `CheckedArithmetic.hpp`, `CheckedAccess.hpp`. Folders are lower-case words
  (`adapters/json`, `templates/casino`). A test file is `<Subject>Test.cpp`.
- A service's operation file, `src/service/<Operation>.cpp`, is named after its operation: it defines
  one method of the service class and that operation's pure `static` members (`service-runtime.md`,
  "Shape").
- **An interface has no `I` prefix**, in its name or its file's: `DataReader`, `Model`,
  `HttpTransport`. That it is abstract is what its pure virtual functions say.
- **Three extensions**: `.hpp` declares, `.cpp` defines, `.tpp` defines a template's members.
  Never `.h` (a third-party tool's output aside, such as sqlpp11's tables or protobuf's `.pb.h`).
- **A header is a pure interface: no function body in a `.hpp`.** Not an inline member, not a
  constructor, not an empty one. `= default`, `= delete` and `= 0` stay on the declaration
  (`virtual ~DataReader() noexcept = default;`): no `.cpp` exists only to default a member. A
  default goes in the `.cpp` only when it needs a type the header leaves incomplete (the
  destructor of a class holding a `std::unique_ptr` to its `Impl`). Default member initialisers
  are data, so they stay.
- **Templates**: when the template is used with a known, closed set of arguments (the eight
  integer widths, the two JSON documents), its members are defined in the `.cpp` and every
  argument is instantiated explicitly at its end. Otherwise its member bodies go in `Name.tpp`
  beside `Name.hpp`, which includes it as its last line, so a reader of the `.hpp` still sees only
  declarations. Prefer a plain function or class to a template.
- **Header and source sit side by side** under `src/`: `src/boxpp/model/ModelValidator.hpp` next
  to `ModelValidator.cpp`. `src/` is the include root (`<boxpp/model/ModelValidator.hpp>`,
  `"logic/core/Catalog.hpp"`); there is no separate `include/` tree, for the libraries (core,
  service) as for the services (decided 2026-12-14; don't propose the `include/` + `src/` split
  again). What isn't public lives under `detail/`.
- A `.cpp` may keep the helper functions only it uses in an unnamed namespace at its top. A helper
  type gets its own file like any other (under `detail/` when it isn't public).
- No umbrella headers: include what you use.
- **Inside each section: types, then constructors, then functions, then data.** Nested types and
  aliases first (the declarations below use them), then the constructors, copy and move
  operations and the destructor, then the other functions (static ones and operators too), then
  the data members (constants too).
- **A class reads from its interface down**: `public:` first, then `protected:`, then `private:`.
  Data members, friends and helper types go at the bottom, so a `class` opens with `public:`. A
  nested type the public interface names is public (a constructor's key is a public class whose
  constructor only its friend can call).
- `tools/boxpp-layout` checks what it can see of these rules (run by the Python suite, so the
  Docker build fails on a violation): no `.h`, PascalCase names without an `I` prefix, no body in a
  `.hpp` (a `*Macros.hpp` holds macros and is exempt), one type or one function set per header,
  named after it, a `.tpp` included last by its `.hpp`, no type of its own in a `.cpp`, and
  public, protected, private in that order in every class, each section in the order above. Its
  `ALLOWED` list names the one exception, with the reason.

## Readable at first sight

Code is read far more than it is written; a construct the reader has to decode is not used.

- No template metaprogramming: no `std::enable_if`, `std::void_t` detection traits, SFINAE, tag
  dispatch or recursive templates. A plain overload, a virtual function or a separate function with
  its own name says the same.
- No immediately-invoked lambda (`const auto x = [&] { … }();`): a value chosen by a condition is a
  ternary or a named function (in the `.cpp`'s unnamed namespace when only that file needs it).
- Names say what a thing is: `templ`, `r`, `R`, `f`, `v` and other abbreviations are spelled out,
  unless the name is a loop index or the one-line lambda parameter it obviously is.
- No `this->`: a member is called by its name (`getSettings()`, `storage_`). A local can't hide one
  (data members end in `_`, a member function that returns something starts with `get`), and a typed
  test's helpers are free function templates over the test's type (`insertDraft<TypeParam>(…)`), not
  fixture members a dependent base would hide.
- A type alias exists only when it names a concept (`Planner`), never to shorten a type.
- `auto` only where the type is written on the same line (`std::make_shared<Foo>()`, a cast) or is
  an iterator, or for the value of a result macro (`const auto latestRowLocked = OR_404(…);`,
  `service-runtime.md`, "Errors in one line"); elsewhere the type is spelled out.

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
- Generated code is not checked; a model's getters and `Fields` members are its spec fields in camelCase
  (`update_id` → `updateId()`, `spec-dialect.md`, "Decided").
- **A function that returns something without changing anything is `getX`** (decided 2026-12-18), `X`
  naming what it returns: a storage read (`getAccount`, `getLatestRowLocked`; never `find…`, `search…`,
  `read…`, `load…`, `fetch…`, `list…`), a service's read operation (`getTransactions`), an accessor
  (`getStorage()`, the generated `getSettings()` and `getNotesPostgres()`), a generated client's read (its
  `operationId`, `getPublicKey`) and a pure computation (`getApprovalComment`, `getTransactionPage`). A
  trailing `Of` goes (`getBalances(account)`) unless two functions would then share a name. Keeping their
  names: commands (a verb: `record`, `approveDeposit`, `post`), predicates (`isOpen`, `hasKycCard`,
  `allowsFlow`: a `bool`), operations and request builders named after their event (`casinoBetPlaced`,
  `depositApproved`) and the plans built for them (`plainBet`, `stakeFromBonusWallet`), error builders
  (`badRequest`), codecs named after their algorithm (`sha256Hex`, `base64Encode`), generated model
  fields (`row.pspId()`) and boxpp's runtime API.
- **A variable takes the name of the getter it is initialised from** (decided 2026-12-18), everywhere
  (boxpp, the services, tests): a function's `getX(…)` gives `x` (`const BillingPlayerProfile profile =
  getPlayers().getProfile(player);`, `… latestRowLocked = tx.getLatestRowLocked(uuid);`), a model's or a
  storage row's getter `x()` gives `x` (`const billing_api::PspId pspId = row.pspId();`). When the name is
  taken in that function (a parameter, a second call of the same getter), the variable says which one
  (`previousProfile`). boxpp's `DataReader::get…Field(name, out)` reads into its argument and answers an
  error, so its result is named `error`, not after it.

## const, initialised in one statement

- **Every variable that is not changed afterwards is `const`** (or `constexpr`), parameters taken
  by value included where the body doesn't reassign them.
- **Initialise in the declaration, in one statement.** No declare-then-assign, no
  `T x; x.a = …; x.b = …;`: build the object in one expression.
  - C++20 code (services, examples, the ledger): designated initialisers,
    with a trailing comma, one member per line (see "Formatting" below)
  - C++17 code (`core/`): brace initialisation in member order, or a factory function.
  - A value chosen by a condition is a ternary or a named function, not a mutable
    variable assigned in branches.
- Mutable state is the exception and must be obvious: an accumulator in a loop, a builder that is
  filled and then returned, an output being assembled. Even then, initialise it in its declaration.

## One spelling per operator

- `&&`, `||`, `!` (and `&`, `|`, `^`, `~`, `!=` …), never the alternative tokens `and`, `or`, `not`,
  `bitand`, `xor`, `not_eq`. `tools/boxpp-nothrow` refuses them in our code and in generated code,
  so the build fails on one (a compiler flag can't do it: sqlpp11's headers use `not`).

## Formatting is clang-format's

- `.clang-format` at the repository root is the style (clang-format 21). Run `tools/boxpp-format`
  before every commit; `.githooks/pre-push` refuses a push that isn't formatted
  (`git config core.hooksPath .githooks` once per clone). Never format generated code.
- **A designated initialiser with more than one member ends with a trailing comma**, so
  clang-format puts each member on its own line:
  ```cpp
  const MoneyConfig::Fields moneyConfig{
    .moneyTypeId = MoneyType::RealMoney,
    .currencyId   = Currency::EUR,
  };
  ```
- Every `if`, `else`, `for` and `while` body is a braced block, one line or not (`InsertBraces`
  adds the braces).
- **One empty line after a control block, a bare scope or a multi-line braced statement**
  (`if`/`else`, `for`, `while`, `switch`, `do`, `try`/`catch`, a `{ … }` scope; a statement whose
  last line starts with `}` and ends it with `;`: a braced initialiser, `create({ … });`, a call
  taking a lambda; not a class, struct, union or enum definition) that another statement follows;
  none before a `}`, an `else`, a `catch`, a `case`/`default:` label or a do-while's `while`.
- **A multi-line declaration or assignment stands apart**: an empty line before it (above the comments
  that lead to it, unless the line there opens a block or is a label) and after it. clang-format aligns
  the `=` of consecutive assignments and has no option to leave a multi-line one out, which pushed its `=`
  (and its whole initialiser) to the column of its neighbours; an empty line ends that alignment.
  Single-line assignments and a designated initialiser's members still align.
- clang-format has no option for these empty lines, so `tools/boxpp-format` adds them afterwards
  (`tools/boxpp_blank_lines.py`) and `--check` checks them.
- No `// clang-format off/on`: the handler macros (`BOXPP_HTTP`, `BOXPP_RMQ`, …) are declared in
  `.clang-format` (`Macros`), so a handler formats like any function. A new macro goes there too.

## Enums come from the spec

- **The YAML enum (`spec/enums/*.yaml`) is the only definition.** Code uses the generated
  `enum class` and its `toInt` / `fromInt` / `toStringStd` (`enums/<Enum>Conversions.hpp`). No
  hand-written `enum`, no numeric constants standing for enum values, no `using X = std::uint32_t`
  where the spec has an enum, and no code that generates YAML from C++ or a test that keeps the
  two in sync.
- A new kind of value (an account type, a template, a result) is a new YAML value first; the
  code follows.
- Raw numbers become enums at the boundary (`fromInt`, which returns `std::nullopt` for an unknown
  value): the database row, the wire, the C API. Inside, only the enum travels.

## No throw: errors are values

boxpp, the examples and every generated file follow one no-throw policy. `tools/boxpp-nothrow`
checks it (run by the Python suite, so the Docker build fails on a violation).

- **Nothing throws.** No `throw` in our code or in what a generator emits. Functions return
  `std::optional<std::string>`, a result struct with `error` / `ok()`, or an outcome enum
  (`core-runtime.md`, "Error model").
  The one standard call allowed to throw is `.at()` where a miss is a bug ("No crash"): in
  `noexcept` code its exception is an immediate stop, never an error path.
- **A programming error is fatal, not thrown**: `boxpp::fatal(message)` (`<boxpp/Fatal.hpp>`) logs
  to stderr and aborts. Only for what can't happen in a correct program (a MIME type registered
  twice, a resource used before `start()`); never for anything input, the network or a database
  can cause.
- **Prefer the library's non-throwing form**, so there is nothing to catch:
  - text to number: `std::from_chars`, never `std::stoi` / `std::stod` / `std::stoull` …
  - containers: `find()` / `boxpp::elementAt` ("No crash") when a miss can happen; `.at()` only
    where a miss is a bug (see "No crash")
  - `std::optional`: `*opt` / `->` after `has_value()`, never `.value()`; `std::variant`:
    `std::get_if`, never `std::get`
  - nlohmann: `json::parse(text, nullptr, false)` then `is_discarded()`; `get_ptr<…>()` or an
    `is_…()` check before `get<…>()`
  - Pistache headers: `tryGet<H>()`, never `get<H>()`
  - Boost.Asio / Beast / `std::filesystem`: the `error_code` overloads
- **Where the library has no non-throwing form** (sqlpp11 and its connectors, redis++, AMQP-CPP,
  Pistache's server, Boost.Regex), catch at the lowest layer: one `try` around the library call
  itself, in the adapter, client or storage function that makes it, turning the exception into
  that function's error value. Never rethrow, never translate one exception into another, never
  let it reach a caller. The `try` line carries `// nothrow: <library>` so the check knows it is a
  boundary; any other `try` fails the check.
- **The handler boundary is the one exception.** A handler body is code boxpp didn't write, and one
  request's bug must never take the service down: every `BOXPP_*` macro runs the body through
  `boxpp::guardHandler` (`HandlerGuard.hpp`), which catches anything that escapes, logs it and
  turns it into that transport's error (HTTP 500, a WebSocket 500 reply, a nack, a Telegram
  "something went wrong", a failed job). Handlers are therefore not `noexcept`. They still
  return their errors as values; the guard is the safety net, free when nothing throws.
- **No `catch (...)` around our own code "just in case".** Our code doesn't throw, and running out
  of resources (`std::bad_alloc`, a `std::thread` the system can't start) is not handled: it
  terminates the process.
- **`noexcept` on every function that can't throw**: the public API of `core/` and `service/`, the
  generated validators, models and `Result` constructors, and every function that catches its
  library at the boundary (not the handlers: see the handler boundary above). A
  `noexcept` function that lets an exception escape terminates the process, which is the point:
  a missed boundary shows up as a crash in tests, not as a slow error path in production.

## No crash: nothing undefined

Nothing in boxpp, the examples or the generated code may be undefined behaviour or crash on bad
input. Together with "No throw" this means: **an access that might miss is checked and its miss is
a value**, never UB (`v[i]`). `tools/boxpp-nothrow` checks the
rules it can see; the rest is review.

- **Checked access only** (`<boxpp/CheckedAccess.hpp>`; all `noexcept`, none throws):
  - an element: `boxpp::elementAt(c, i)` → pointer or `nullptr`; `firstOf(c)` / `lastOf(c)`
    instead of `front()` / `back()`; a range-for or an algorithm when every element is visited
  - a character while parsing: `boxpp::charAt(text, i)` → `'\0'` past the end
  - part of a string: `boxpp::slice(text, pos, len)` → clamped `std::string_view`, never `substr`
  - a map: `boxpp::valueAt(m, key)` / `find()`, never `m[key]` (it inserts);
    writing is `insert_or_assign` / `emplace`
  - no subscript `[]` at all, so the check can see it: a library whose only API is
    `operator[]` (nlohmann's object writes, RapidJSON) is called on a line marked
    `// safe: <why>`, after the check that makes it safe (the value is an object)
- **`.at()` is allowed** (`vector`, `string`, `array`, `map`, nlohmann's `json`), as the bounds-checked
  form of `[]`, where a miss is a bug: the index or key is known to be there (a loop bound, a
  key the code inserted). A miss throws `std::out_of_range`, which inside a `noexcept` function
  stops the process at once: defined, like `boxpp::fatal`, never undefined behaviour (in a
  handler body, the handler boundary turns it into the transport's error instead). Where a miss
  can come from input, a database or the network, use the checked access above, so the miss
  becomes an error value instead of a stop. Never catch what `.at()` throws.
- **Every dereference is checked first**: `*p`, `p->`, `*opt`, `opt->` only after `if (p)` /
  `has_value()` in the same function, or on a reference/`not_null` contract the type states. Prefer
  `if (const auto* x = elementAt(…))`, `value_or(…)`.
- **Integers**: a narrowing `static_cast` only after a range check (`fromInt` for enums); no
  division or modulo by a value that can be zero; no signed overflow (check before adding or
  multiplying untrusted values); text to number only through `std::from_chars`
  (`boxpp::detail::numberFromText`), which checks range and the whole text.
- **No raw memory**: no `new`/`delete` (`std::make_unique` / `std::make_shared`), no C string or
  memory functions (`strcpy`, `sprintf`, `memcpy`, `atoi`, `strlen` …), no C arrays
  (`std::array`), no `reinterpret_cast` / `const_cast` except at a C or library boundary marked
  `// safe: <why>`.
- **No `abort`, `exit` or `assert`** as error handling: `boxpp::fatal` is the one way to stop on a
  programming error.
- **Lifetimes**: never keep a `std::string_view`, pointer or iterator past the owner it points
  into (a temporary string, a container that grows); never use an object after `std::move`; a
  `std::function` is called only when it is set.
- **Threads**: state shared between threads is behind its mutex or atomic; a callback that runs on
  another thread captures nothing that can die before it runs.
