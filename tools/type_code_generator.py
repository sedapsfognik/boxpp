#!/usr/bin/env python3

"""Generates the C++ strong types of a project's spec/types/*.yaml.

    python3 type_code_generator.py <spec/types dir> <output dir> --namespace=<ns> [--stamp=<file>]
    python3 type_code_generator.py --boxpp <output dir> [--list]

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
    private:  constructor (generated code uses boxpp::detail::StrongTypeAccess)
    };
    }
    + std::hash<ns::NoteId>

There are no conversions to or from any other type — not even its parent: a
NoteId and a TableId are different types even though both are u64.

A project's run skips boxpp's own types. `--boxpp` generates those instead —
once, by boxpp core, into namespace boxpp, as <output dir>/<name>.hpp
(uuid.hpp → boxpp::Uuid, base64.hpp → boxpp::Base64), included through
<boxpp/types/<name>.hpp>, which adds their free functions. timestamp and ms
are std::chrono types (representations), not classes. `--list` prints the
files `--boxpp` writes, without writing them.
"""

from __future__ import annotations

import sys
from pathlib import Path
from typing import List

from boxpp_types import (
    FLOAT_PRIMITIVES,
    INTEGER_PRIMITIVES,
    TypeInfo,
    TypeRegistry,
    load_registry_or_exit,
)

__version__ = "1.0"


def _cpp_string_literal(s: str) -> str:
    return "R\"boxpp(" + s + ")boxpp\""


def _validator(t: TypeInfo):
    """(include, validator declaration) for t's root primitive and resolved constraints."""
    root = t.root
    cpp = t.root_cpp
    name = f"\"{t.name}\""
    if root in INTEGER_PRIMITIVES or root in FLOAT_PRIMITIVES:
        cls = "IntegerFieldValidator" if root in INTEGER_PRIMITIVES else "DoubleFieldValidator"
        inc = "integer_field_validator.hpp" if root in INTEGER_PRIMITIVES else "double_field_validator.hpp"

        def bound(v):
            if v is None:
                return "std::nullopt"
            literal = str(int(v)) if root in INTEGER_PRIMITIVES else repr(float(v))
            if root.startswith("u") and root in INTEGER_PRIMITIVES:
                literal += "ull"
            elif root in INTEGER_PRIMITIVES:
                literal += "ll"
            return f"std::make_optional(static_cast<{cpp}>({literal}))"

        decl = f"boxpp::{cls}<{cpp}> validator{{{name}, {bound(t.minimum)}, {bound(t.maximum)}, false, false}}"
        return f"<boxpp/validators/field/{inc}>", decl
    if root == "string":
        pattern = t.combined_pattern()
        p = _cpp_string_literal(pattern) if pattern else "std::nullopt"
        mn = f"std::optional<std::size_t>{{{t.min_length}}}" if t.min_length is not None else "std::nullopt"
        mx = f"std::optional<std::size_t>{{{t.max_length}}}" if t.max_length is not None else "std::nullopt"
        decl = f"boxpp::StringFieldValidator validator{{{name}, {p}, {mn}, {mx}, std::nullopt, false, false}}"
        return "<boxpp/validators/field/string_validator.hpp>", decl
    # bool: no constraints
    return "<boxpp/validators/field/bool_field_validator.hpp>", f"boxpp::BoolFieldValidator validator{{{name}, false, false}}"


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
    for p in t.patterns:
        c.append(f"pattern {p}")
    if c:
        lines.append(f"/// Constraints: {'; '.join(c)}")
    return lines


def generate_header(t: TypeInfo, registry: TypeRegistry, namespace: str) -> str:
    cls = t.cpp_class
    value_type = t.value_cpp(registry)
    rep = registry.nearest_representation(t.parent)
    wire_expr = rep.rep_to.replace("{value}", "value") if rep else "value"
    validator_include, validator_decl = _validator(t)

    includes = {"<boxpp/types/strong_type.hpp>", validator_include, "<cstddef>", "<cstdint>", "<functional>",
                "<optional>", "<string>", "<utility>"}
    if rep and rep.include:
        includes.add(rep.include)

    hash_expr = f"std::hash<{t.root_cpp}>{{}}(static_cast<{t.root_cpp}>({rep.rep_to.replace('{value}', 'v.value()')}))" \
        if rep else f"std::hash<{value_type}>{{}}(v.value())"

    out: List[str] = []
    out.append(f"// Auto-generated by type_code_generator v{__version__} from {Path(t.source).name} — DO NOT EDIT\n")
    out.append("#pragma once\n\n")
    for inc in sorted(includes):
        out.append(f"#include {inc}\n")
    out.append("\n")
    out.append(f"namespace {namespace}\n{{\n\n")
    out.extend(line + "\n" for line in _describe(t))
    out.append("///\n")
    out.append("/// A strong type: create() validates, value() extracts. It never converts to or\n")
    out.append("/// from another type (not even its parent).\n")
    out.append(f"class {cls} final\n{{\npublic:\n")
    out.append(f"  using value_type = {value_type};\n\n")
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


def main_boxpp(out_dir: Path, list_only: bool) -> int:
    registry = load_registry_or_exit()
    types = _boxpp_types(registry)
    if list_only:
        for t in types:
            print(out_dir / f"{t.name}.hpp")
        return 0
    out_dir.mkdir(parents=True, exist_ok=True)
    for t in types:
        (out_dir / f"{t.name}.hpp").write_text(generate_header(t, registry, "boxpp"), encoding="utf-8")
        print(f"Generated: {out_dir / (t.name + '.hpp')}")
    return 0


def main(argv: List[str]) -> int:
    args = [a for a in argv[1:] if not a.startswith("--")]
    opts = dict(a[2:].split("=", 1) for a in argv[1:] if a.startswith("--") and "=" in a)
    if "--boxpp" in argv[1:]:
        if len(args) != 1:
            print(__doc__)
            return 1
        return main_boxpp(Path(args[0]), "--list" in argv[1:])
    if len(args) != 2:
        print(__doc__)
        return 1
    types_dir, out_dir = Path(args[0]), Path(args[1])
    namespace = opts.get("namespace", "boxpp")

    registry = load_registry_or_exit(str(types_dir))
    out_dir.mkdir(parents=True, exist_ok=True)
    written = 0
    for t in sorted(registry.types.values(), key=lambda x: x.name):
        if t.is_boxpp or t.kind != "strong":
            continue
        if not str(Path(t.source).resolve()).startswith(str(types_dir.resolve())):
            continue
        (out_dir / f"{t.cpp_class}.hpp").write_text(generate_header(t, registry, namespace), encoding="utf-8")
        written += 1
        print(f"Generated: {out_dir / (t.cpp_class + '.hpp')}")
    if "stamp" in opts:
        Path(opts["stamp"]).write_text(f"{written} type(s)\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
