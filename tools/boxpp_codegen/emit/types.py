
"""The C++ strong types of a project's spec/types/*.yaml.

    boxpp types <spec/types dir> -o <dir> [--namespace <ns>] [--stamp <file>] [--list]
    boxpp types --boxpp -o <dir> [--list]

For every *strong* type (a derived type without a `cpp:` block) it writes four files into
the output dir: <Class>.hpp declares the class, <Class>.cpp defines its members, and
<Class>Hash.hpp / <Class>Hash.cpp are its std::hash (included only where a type keys an
unordered container). <Class>.hpp:

    namespace <ns> {
    class NoteId final {
    public:
      using value_type = uint64_t;                 // the root primitive, or the
                                                   // parent's C++ representation
      static boxpp::ValueResult<NoteId> create(value_type) noexcept;  // validates
      const value_type& value() const noexcept;                        // extracts
      ==, !=, <  — only against the same type
      using lineage = boxpp::TypeList<NoteId, …>   // a number: itself and its strong ancestors
    private:  constructor (generated code uses boxpp::detail::StrongTypeAccess)
    };
    }

There are no conversions to or from any other type — not even its parent: a
NoteId and a TableId are different types even though both are u64.

A *number* (its chain ends at an integer or floating-point primitive, with no
representation on the way) also derives from boxpp::StrongNumber and lists its
`lineage`, which gives it its root primitive's arithmetic and comparisons
(<boxpp/types/StrongNumberArithmetic.hpp>): every result is the root primitive, so it is
typed again only through create(). The other operand is a primitive number or a
strong type of its own line (an ancestor or a descendant, never a sibling).

A project's run skips boxpp's own types. `--boxpp` generates those instead —
once, by boxpp core, into namespace boxpp, as <output dir>/<Class>.hpp and the rest
(Uuid.hpp → boxpp::Uuid, Base64.hpp → boxpp::Base64), included as
<boxpp/types/<Class>.hpp>. Their free functions are hand-written beside them
(<boxpp/types/UuidGeneration.hpp>, <boxpp/types/Base64Encoding.hpp>). timestamp and ms
are std::chrono types (representations), not classes. `--list` prints the
files a run writes, without writing them (CMake compiles the .cpp files).
"""

from __future__ import annotations

import sys
from pathlib import Path
from typing import List, Optional, Tuple

from boxpp_codegen.common.output import banner, write_file
from boxpp_codegen.spec.types import (
    FLOAT_PRIMITIVES,
    INTEGER_PRIMITIVES,
    TypeInfo,
    TypeRegistry,
    load_registry_or_exit,
)


def _cpp_string_literal(s: str) -> str:
    return "R\"boxpp(" + s + ")boxpp\""


def _validator(t: TypeInfo):
    """(include, validator declaration) for t's root primitive and resolved constraints."""
    root = t.root
    cpp = t.root_cpp
    name = f"\"{t.name}\""
    if root in INTEGER_PRIMITIVES or root in FLOAT_PRIMITIVES:
        cls = "IntegerFieldValidator" if root in INTEGER_PRIMITIVES else "DoubleFieldValidator"
        inc = "IntegerFieldValidator.hpp" if root in INTEGER_PRIMITIVES else "DoubleFieldValidator.hpp"

        def bound(v):
            if v is None:
                return "std::nullopt"
            literal = str(int(v)) if root in INTEGER_PRIMITIVES else repr(float(v))
            if root.startswith("u") and root in INTEGER_PRIMITIVES:
                literal += "ull"
            elif root in INTEGER_PRIMITIVES:
                literal += "ll"
            return f"std::make_optional(static_cast<{cpp}>({literal}))"

        excluded = ""
        if t.excluded:
            suffix = "ull" if root.startswith("u") else "ll"
            excluded = f", std::vector<{cpp}>{{{', '.join(f'static_cast<{cpp}>({v}{suffix})' for v in t.excluded)}}}"
        decl = f"boxpp::{cls}<{cpp}> validator{{{name}, {bound(t.minimum)}, {bound(t.maximum)}, false, false{excluded}}}"
        return f"<boxpp/validators/field/{inc}>", decl
    if root == "string":
        pattern = t.combined_pattern()
        p = _cpp_string_literal(pattern) if pattern else "std::nullopt"
        mn = f"std::optional<std::uint64_t>{{{t.min_length}}}" if t.min_length is not None else "std::nullopt"
        mx = f"std::optional<std::uint64_t>{{{t.max_length}}}" if t.max_length is not None else "std::nullopt"
        decl = f"boxpp::StringFieldValidator validator{{{name}, {p}, {mn}, {mx}, std::nullopt, false, false}}"
        return "<boxpp/validators/field/StringFieldValidator.hpp>", decl
    # bool: no constraints
    return "<boxpp/validators/field/BoolFieldValidator.hpp>", f"boxpp::BoolFieldValidator validator{{{name}, false, false}}"


def _describe(t: TypeInfo) -> List[str]:
    lines = [f"/// {t.name}: {' -> '.join(t.chain)}"]
    if t.description:
        for chunk in t.description.splitlines():
            lines.append(f"/// {chunk}")
    c = []
    if t.minimum is not None:
        c.append(f"minimum {int(t.minimum) if float(t.minimum).is_integer() else t.minimum}")
    if t.maximum is not None:
        c.append(f"maximum {int(t.maximum) if float(t.maximum).is_integer() else t.maximum}")
    if t.min_length is not None:
        c.append(f"minLength {t.min_length}")
    if t.max_length is not None:
        c.append(f"maxLength {t.max_length}")
    if t.excluded:
        c.append(f"except {t.excluded}")
    for p in t.patterns:
        c.append(f"pattern {p}")
    if c:
        lines.append(f"/// Constraints: {'; '.join(c)}")
    return lines


def _lineage(t: TypeInfo, registry: TypeRegistry, namespace: str) -> Optional[List[Tuple[str, str]]]:
    """(namespace, class) of t and its strong ancestors when t is a number, else None."""
    if t.root not in INTEGER_PRIMITIVES and t.root not in FLOAT_PRIMITIVES:
        return None
    if registry.nearest_representation(t.parent) is not None:
        return None
    line = []
    for name in t.chain[:-1]:
        a = registry.types.get(name)
        if a is None or a.kind != "strong":
            return None
        line.append(("boxpp" if a.is_boxpp else namespace, a.cpp_class))
    return line


def _includes(lines) -> str:
    return "".join(f"#include {inc}\n" for inc in sorted(lines))


def generate_header(t: TypeInfo, registry: TypeRegistry, namespace: str) -> str:
    """<Class>.hpp: the strong type, declared."""
    cls = t.cpp_class
    lineage = _lineage(t, registry, namespace)
    value_type = t.value_cpp(registry)
    rep = registry.nearest_representation(t.parent)

    includes = {"<boxpp/types/StrongTypeAccess.hpp>", "<boxpp/types/ValueResult.hpp>", "<cstdint>", "<optional>",
                "<string>"}
    if rep and rep.include:
        includes.add(rep.include)
    if lineage:
        includes.add("<boxpp/types/StrongNumber.hpp>")
        includes.add("<boxpp/types/StrongNumberArithmetic.hpp>")
        includes.add("<boxpp/types/TypeList.hpp>")

    out: List[str] = []
    out.append(banner("types", Path(t.source).name) + "\n")
    out.append("#pragma once\n\n")
    out.append(_includes(includes))
    out.append("\n")
    out.append(f"namespace {namespace}\n{{\n\n")
    ancestors = [c for ns, c in (lineage or [])[1:] if ns == namespace]
    for c in ancestors:
        out.append(f"class {c};\n")
    if ancestors:
        out.append("\n")
    out.extend(line + "\n" for line in _describe(t))
    out.append("///\n")
    out.append("/// A strong type: create() validates, value() extracts. It never converts to or\n")
    out.append(f"/// from another type (not even its parent). Its std::hash is in {cls}Hash.hpp.\n")
    if lineage:
        out.append(f"/// A number: it has {t.root_cpp}'s arithmetic and comparisons, and every result is a\n")
        out.append(f"/// {t.root_cpp} (<boxpp/types/StrongNumberArithmetic.hpp>); create() types it again.\n")
        out.append(f"class {cls} final : public boxpp::StrongNumber\n{{\npublic:\n")
    else:
        out.append(f"class {cls} final\n{{\npublic:\n")
    out.append(f"  using value_type = {value_type};\n")
    if lineage:
        names = ", ".join(c if ns == namespace else f"{ns}::{c}" for ns, c in lineage)
        out.append(f"  using lineage    = boxpp::TypeList<{names}>;\n")
    out.append("\n")
    out.append(f"  /// The value as a {cls}, or the error that says which constraint it breaks.\n")
    out.append(f"  static boxpp::ValueResult<{cls}> create(value_type value) noexcept;\n\n")
    out.append("  const value_type& value() const noexcept;\n")
    out.append("  /// The value as text: a number in decimal, a bool as true or false, a string as it is.\n")
    out.append("  std::string toString() const noexcept;\n\n")
    out.append(f"  bool operator==(const {cls}& other) const noexcept;\n")
    out.append(f"  bool operator!=(const {cls}& other) const noexcept;\n")
    out.append(f"  bool operator<(const {cls}& other) const noexcept;\n\n")
    out.append("private:\n")
    out.append("  // Generated code builds one from a value it has already checked (StrongTypeAccess).\n")
    out.append("  friend struct boxpp::detail::StrongTypeAccess;\n")
    out.append(f"  explicit {cls}(value_type value) noexcept;\n\n")
    out.append("  value_type value_;\n};\n\n")
    out.append(f"}} // namespace {namespace}\n")
    return "".join(out)


def _to_string_body(t: TypeInfo, wire: str) -> str:
    """The body of toString(): the wire value (a representation's primitive) as text."""
    if t.root == "string":
        return f"  return std::string({wire});\n"
    if t.root == "bool":
        return f"  return {wire} ? \"true\" : \"false\";\n"
    if t.root in FLOAT_PRIMITIVES:
        return ("  std::array<char, 32> digits{};\n"
                f"  const std::to_chars_result written = std::to_chars(digits.data(), digits.data() + digits.size(), {wire});\n"
                "  return std::string(digits.data(), written.ptr);\n")
    return f"  return std::to_string({wire});\n"


def generate_impl(t: TypeInfo, registry: TypeRegistry, namespace: str) -> str:
    """<Class>.cpp: create() (the constraints, checked by a field validator), value(), the
    comparisons and the constructor."""
    cls = t.cpp_class
    rep = registry.nearest_representation(t.parent)
    wire_expr = rep.rep_to.replace("{value}", "value") if rep else "value"
    validator_include, validator_decl = _validator(t)

    out: List[str] = []
    out.append(banner("types", Path(t.source).name) + "\n")
    out.append(f"#include \"{cls}.hpp\"\n\n")
    out.append(_includes({validator_include, "<utility>", "<string>", "<array>", "<charconv>"} if t.root in FLOAT_PRIMITIVES
                         else {validator_include, "<utility>", "<string>"}))
    out.append("\n")
    out.append(f"namespace {namespace}\n{{\n\n")
    out.append(f"boxpp::ValueResult<{cls}> {cls}::create(value_type value) noexcept\n{{\n")
    out.append(f"  static const {validator_decl};\n")
    out.append(f"  std::optional<std::string> error = validator.validateValue({wire_expr});\n")
    out.append("  if (error)\n  {\n")
    out.append("    return {std::nullopt, std::move(error)};\n  }\n")
    out.append(f"  return {{{cls}(std::move(value)), std::nullopt}};\n}}\n\n")
    out.append(f"const {cls}::value_type& {cls}::value() const noexcept\n{{\n  return value_;\n}}\n\n")
    out.append(f"std::string {cls}::toString() const noexcept\n{{\n{_to_string_body(t, rep.rep_to.replace('{value}', 'value_') if rep else 'value_')}}}\n\n")
    out.append(f"bool {cls}::operator==(const {cls}& other) const noexcept\n{{\n  return value_ == other.value_;\n}}\n\n")
    out.append(f"bool {cls}::operator!=(const {cls}& other) const noexcept\n{{\n  return !(value_ == other.value_);\n}}\n\n")
    out.append(f"bool {cls}::operator<(const {cls}& other) const noexcept\n{{\n  return value_ < other.value_;\n}}\n\n")
    out.append(f"{cls}::{cls}(value_type value) noexcept\n  : value_(std::move(value))\n{{\n}}\n\n")
    out.append(f"}} // namespace {namespace}\n")
    return "".join(out)


def generate_hash_header(t: TypeInfo, namespace: str) -> str:
    """<Class>Hash.hpp: std::hash of the type, declared (a key of std::unordered_map or _set)."""
    cls = t.cpp_class
    return (f"{banner('types', Path(t.source).name)}\n"
            "#pragma once\n\n"
            f"#include \"{cls}.hpp\"\n\n"
            "#include <cstddef>\n#include <functional>\n\n"
            f"/// A {cls} keys a std::unordered_map or std::unordered_set: the hash of its value.\n"
            "template<>\n"
            f"struct std::hash<{namespace}::{cls}>\n{{\n"
            f"  std::size_t operator()(const {namespace}::{cls}& key) const noexcept;\n}};\n")


def generate_hash_impl(t: TypeInfo, registry: TypeRegistry, namespace: str) -> str:
    """<Class>Hash.cpp: the hash of the type's value (a representation's wire value)."""
    cls = t.cpp_class
    rep = registry.nearest_representation(t.parent)
    value_type = t.value_cpp(registry)
    hashed = (f"std::hash<{t.root_cpp}>{{}}(static_cast<{t.root_cpp}>({rep.rep_to.replace('{value}', 'key.value()')}))"
              if rep else f"std::hash<{value_type}>{{}}(key.value())")
    return (f"{banner('types', Path(t.source).name)}\n"
            f"#include \"{cls}Hash.hpp\"\n\n"
            f"std::size_t std::hash<{namespace}::{cls}>::operator()(const {namespace}::{cls}& key) const noexcept\n{{\n"
            f"  return {hashed};\n}}\n")


def type_files(t: TypeInfo, registry: TypeRegistry, namespace: str):
    """(file name, content) of every file of one strong type."""
    cls = t.cpp_class
    return [(f"{cls}.hpp", lambda: generate_header(t, registry, namespace)),
            (f"{cls}.cpp", lambda: generate_impl(t, registry, namespace)),
            (f"{cls}Hash.hpp", lambda: generate_hash_header(t, namespace)),
            (f"{cls}Hash.cpp", lambda: generate_hash_impl(t, registry, namespace))]


def _write_or_list(types: List[TypeInfo], registry: TypeRegistry, namespace: str, out_dir: Path,
                   list_only: bool) -> int:
    written = 0
    for t in types:
        for file_name, content in type_files(t, registry, namespace):
            if list_only:
                print(out_dir / file_name)
            else:
                write_file(out_dir / file_name, content())
                print(f"Generated: {out_dir / file_name}")
        written += 1
    return written


def _boxpp_types(registry: TypeRegistry) -> List[TypeInfo]:
    return [t for t in sorted(registry.types.values(), key=lambda x: x.name) if t.is_boxpp and t.kind == "strong"]


def run_boxpp(out_dir: Path, list_only: bool = False) -> None:
    """boxpp's own strong types (uuid, base64) into namespace boxpp; list_only prints the files instead."""
    out_dir = Path(out_dir)
    registry = load_registry_or_exit()
    _write_or_list(_boxpp_types(registry), registry, "boxpp", out_dir, list_only)


def run(types_dir: Path, out_dir: Path, namespace: str = "boxpp", stamp: Optional[Path] = None,
        list_only: bool = False) -> None:
    """The project's strong types (those in types_dir) into out_dir; stamp is touched for CMake;
    list_only prints the files instead of writing them."""
    types_dir, out_dir = Path(types_dir), Path(out_dir)
    registry = load_registry_or_exit(str(types_dir))
    project_types = [t for t in sorted(registry.types.values(), key=lambda x: x.name)
                     if not t.is_boxpp and t.kind == "strong"
                     and str(Path(t.source).resolve()).startswith(str(types_dir.resolve()))]
    if not list_only:
        out_dir.mkdir(parents=True, exist_ok=True)
    written = _write_or_list(project_types, registry, namespace, out_dir, list_only)
    if stamp is not None and not list_only:
        Path(stamp).write_text(f"{written} type(s)\n", encoding="utf-8")
