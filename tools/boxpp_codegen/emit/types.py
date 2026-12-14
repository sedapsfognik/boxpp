
"""The C++ strong types of a project's spec/types/*.yaml.

    boxpp types <spec/types dir> -o <dir> [--namespace <ns>] [--stamp <file>]
    boxpp types --boxpp -o <dir> [--list]

For every *strong* type (a derived type without a `cpp:` block) it writes
<output dir>/<Pascal(name)>.hpp:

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
    + std::hash<ns::NoteId>

There are no conversions to or from any other type — not even its parent: a
NoteId and a TableId are different types even though both are u64.

A *number* (its chain ends at an integer or floating-point primitive, with no
representation on the way) also derives from boxpp::StrongNumber and lists its
`lineage`, which gives it its root primitive's arithmetic and comparisons
(<boxpp/types/StrongNumberArithmetic.hpp>): every result is the root primitive, so it is
typed again only through create(). The other operand is a primitive number or a
strong type of its own line (an ancestor or a descendant, never a sibling).

A project's run skips boxpp's own types. `--boxpp` generates those instead —
once, by boxpp core, into namespace boxpp, as <output dir>/<Class>.hpp
(Uuid.hpp → boxpp::Uuid, Base64.hpp → boxpp::Base64), included as
<boxpp/types/<Class>.hpp>. Their free functions are hand-written beside them
(<boxpp/types/UuidGeneration.hpp>, <boxpp/types/Base64Encoding.hpp>). timestamp and ms
are std::chrono types (representations), not classes. `--list` prints the
files `--boxpp` writes, without writing them.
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


def generate_header(t: TypeInfo, registry: TypeRegistry, namespace: str) -> str:
    cls = t.cpp_class
    lineage = _lineage(t, registry, namespace)
    value_type = t.value_cpp(registry)
    rep = registry.nearest_representation(t.parent)
    wire_expr = rep.rep_to.replace("{value}", "value") if rep else "value"
    validator_include, validator_decl = _validator(t)

    includes = {"<boxpp/types/StrongTypeAccess.hpp>", "<boxpp/types/ValueResult.hpp>", validator_include, "<cstddef>", "<cstdint>", "<functional>",
                "<optional>", "<string>", "<utility>"}
    if rep and rep.include:
        includes.add(rep.include)
    if lineage:
        includes.add("<boxpp/types/StrongNumber.hpp>")
        includes.add("<boxpp/types/StrongNumberArithmetic.hpp>")
        includes.add("<boxpp/types/TypeList.hpp>")

    hash_expr = f"std::hash<{t.root_cpp}>{{}}(static_cast<{t.root_cpp}>({rep.rep_to.replace('{value}', 'v.value()')}))" \
        if rep else f"std::hash<{value_type}>{{}}(v.value())"

    out: List[str] = []
    out.append(banner("types", Path(t.source).name) + "\n")
    out.append("#pragma once\n\n")
    for inc in sorted(includes):
        out.append(f"#include {inc}\n")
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
    out.append("/// from another type (not even its parent).\n")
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
    out.append(f"  static boxpp::ValueResult<{cls}> create(value_type value) noexcept\n  {{\n")
    out.append(f"    static const {validator_decl};\n")
    out.append(f"    if (auto err = validator.validateValue({wire_expr}))\n    {{\n")
    out.append("      return { std::nullopt, std::move(err) };\n    }\n")
    out.append(f"    return {{ {cls}(std::move(value)), std::nullopt }};\n  }}\n\n")
    out.append("  const value_type& value() const noexcept\n  {\n    return value_;\n  }\n\n")
    out.append(f"  bool operator==(const {cls}& other) const noexcept\n  {{\n    return value_ == other.value_;\n  }}\n")
    out.append(f"  bool operator!=(const {cls}& other) const noexcept\n  {{\n    return !(value_ == other.value_);\n  }}\n")
    out.append(f"  bool operator<(const {cls}& other) const noexcept\n  {{\n    return value_ < other.value_;\n  }}\n\n")
    out.append("private:\n")
    out.append("  friend struct boxpp::detail::StrongTypeAccess;\n")
    out.append(f"  explicit {cls}(value_type value) noexcept : value_(std::move(value))\n  {{\n  }}\n\n")
    out.append("  value_type value_;\n};\n\n")
    out.append(f"}} // namespace {namespace}\n\n")
    out.append("template<>\n")
    out.append(f"struct std::hash<{namespace}::{cls}>\n{{\n")
    out.append(f"  std::size_t operator()(const {namespace}::{cls}& v) const noexcept\n  {{\n")
    out.append(f"    return {hash_expr};\n  }}\n}};\n")
    return "".join(out)


def _boxpp_types(registry: TypeRegistry) -> List[TypeInfo]:
    return [t for t in sorted(registry.types.values(), key=lambda x: x.name) if t.is_boxpp and t.kind == "strong"]


def run_boxpp(out_dir: Path, list_only: bool = False) -> None:
    """boxpp's own strong types (uuid, base64) into namespace boxpp; list_only prints the files instead."""
    out_dir = Path(out_dir)
    registry = load_registry_or_exit()
    types = _boxpp_types(registry)
    for t in types:
        if list_only:
            print(out_dir / f"{t.cpp_class}.hpp")
        else:
            write_file(out_dir / f"{t.cpp_class}.hpp", generate_header(t, registry, "boxpp"))
            print(f"Generated: {out_dir / (t.cpp_class + '.hpp')}")


def run(types_dir: Path, out_dir: Path, namespace: str = "boxpp", stamp: Optional[Path] = None) -> None:
    """The project's strong types (those in types_dir) into out_dir; stamp is touched for CMake."""
    types_dir, out_dir = Path(types_dir), Path(out_dir)
    registry = load_registry_or_exit(str(types_dir))
    out_dir.mkdir(parents=True, exist_ok=True)
    written = 0
    for t in sorted(registry.types.values(), key=lambda x: x.name):
        if t.is_boxpp or t.kind != "strong":
            continue
        if not str(Path(t.source).resolve()).startswith(str(types_dir.resolve())):
            continue
        write_file(out_dir / f"{t.cpp_class}.hpp", generate_header(t, registry, namespace))
        written += 1
        print(f"Generated: {out_dir / (t.cpp_class + '.hpp')}")
    if stamp is not None:
        Path(stamp).write_text(f"{written} type(s)\n", encoding="utf-8")
