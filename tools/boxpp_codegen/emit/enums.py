"""Enum headers: one `<Name>.hpp` per enum spec (the grammar is in spec/enums.py).

    boxpp enums <enum.yaml>... -o <dir> [--namespace <ns>]
"""

import os
import sys
from pathlib import Path
from typing import Dict, List, Tuple, Optional

from boxpp_codegen.common.output import banner, write_file
from boxpp_codegen.common.errors import SpecError
from boxpp_codegen.common.naming import camel
from boxpp_codegen.spec.enums import parse_enum_yaml


def library_from_int_hook(name: str, ns: str) -> str:
    """Specialise boxpp::fromInt for an enum generated outside namespace boxpp.

    boxpp::IntegerEnumFieldValidator<E> validates through boxpp::fromInt<E>;
    the enum's own fromInt lives in the project namespace, so forward to it.
    """
    if ns == "boxpp":
        return ""
    return (
        "\n// boxpp::IntegerEnumFieldValidator<" + name + "> validates through boxpp::fromInt.\n"
        "namespace boxpp {\n"
        "template<typename T> std::optional<T> fromInt(std::underlying_type_t<T> value) noexcept;\n"
        "template<>\n"
        f"inline std::optional<{ns}::{name}> fromInt<{ns}::{name}>(std::underlying_type_t<{ns}::{name}> value) noexcept {{\n"
        f"  return {ns}::fromInt<{ns}::{name}>(value);\n"
        "}\n"
        "} // namespace boxpp\n"
    )


def underlying_type(name: str, numbers: List[int]) -> str:
    """The smallest integer type that holds every value (unsigned unless one is negative)."""
    low, high = min(numbers), max(numbers)
    for bits in (8, 16, 32, 64):
        if low >= 0 and high < 2 ** bits:
            return f"uint{bits}_t"
        if low >= -(2 ** (bits - 1)) and high < 2 ** (bits - 1):
            return f"int{bits}_t"
    raise SystemExit(f"Error: enum '{name}' has a value outside the 64-bit range")


def generate_enum_header(source: str, name: str, description: str, values: List[Tuple[str, int]],
                         groups, set_groups, pot_type, str_aliases,
                         namespace: str = "boxpp") -> str:
    # Build reverse alias map
    alias_display = {}  # EnumName -> display string override for toStringStd
    alias_entries = []  # (alias_str, EnumName) extra entries for fromString
    for enum_name, aliases in str_aliases.items():
        if aliases:
            alias_display[enum_name] = aliases[0]
            for a in aliases:
                alias_entries.append((a, enum_name))

    # Find the "zero / default" value name
    default_val = values[0][0]
    for vn, vi in values:
        if vi == 0:
            default_val = vn
            break

    set_include = "\n#include <set>" if (groups or set_groups) else ""
    underlying = underlying_type(name, [v for _, v in values])
    ut = f"std::underlying_type_t<{name}>"

    # ═══════════════════════════════════════════════════════════════════════════
    # FILE HEADER + ENUM DEFINITION
    # ═══════════════════════════════════════════════════════════════════════════
    out = f"""{banner("enums", source)}
#pragma once

#include <array>
#include <string>
#include <string_view>
#include <cstdint>
#include <optional>
#include <type_traits>{set_include}

namespace {namespace} {{

/**
 * @brief {description}
 */
enum class {name} : {underlying} {{
"""
    for value_name, value_int in values:
        out += f"  {value_name} = {value_int},\n"
    out += f"}}; // enum class {name}\n"


    # ═══════════════════════════════════════════════════════════════════════════
    # DECLARATIONS
    # ═══════════════════════════════════════════════════════════════════════════
    out += f"""
// ─────────────────────────────────────────────────────────────────────────────
// Declarations
// ─────────────────────────────────────────────────────────────────────────────

// Conversion
inline std::optional<std::string_view> toString({name} value) noexcept;
inline std::string                     toStringStd({name} value) noexcept;
inline {ut} toInt({name} value) noexcept;
"""

    # Template declarations (must stay in declarations)
    out += f"""
// Templates (must be declared before use)
template<typename T> std::optional<T> fromString(std::string_view str) noexcept;
template<typename T> std::optional<T> fromInt(std::underlying_type_t<T> value) noexcept;
// Every value, in the spec's order (seeding a catalog table, checking a switch covers them all).
template<typename T> constexpr auto allValues() noexcept;
"""

    # Group + set-group declarations
    if groups:
        out += "\n// Classifiers\n"
        for fn_name in groups:
            out += f"inline bool {fn_name}({name} value) noexcept;\n"
            out += f"template<typename T, typename = std::enable_if_t<std::is_integral_v<T>>> inline bool {fn_name}(T value) noexcept;\n"
            if fn_name.startswith('is') and fn_name[2:3].isupper():
                getter_name = 'get' + fn_name[2:]
                out += f"inline const std::set<{ut}>& {getter_name}() noexcept;\n"
    if set_groups:
        out += "\n// Set helpers\n"
        for fn_name in set_groups:
            camel_fn = camel(fn_name)
            out += f"inline const std::set<{ut}>& {camel_fn}() noexcept;\n"
    if pot_type:
        out += f"\ninline std::string getPotTypeStr({name} value) noexcept;\n"

    # ═══════════════════════════════════════════════════════════════════════════
    # DEFINITIONS
    # ═══════════════════════════════════════════════════════════════════════════
    out += f"""
// ─────────────────────────────────────────────────────────────────────────────
// Definitions
// ─────────────────────────────────────────────────────────────────────────────

inline std::optional<std::string_view> toString({name} value) noexcept {{
  switch (value) {{
"""
    for value_name, _ in values:
        out += f'    case {name}::{value_name}: return "{value_name}";\n'
    out += "    default: return std::nullopt;\n  }\n}\n"

    out += f"\ninline std::string toStringStd({name} value) noexcept {{\n"
    if alias_display:
        out += "  switch (value) {\n"
        for enum_name, alias_str in alias_display.items():
            out += f'    case {name}::{enum_name}: return "{alias_str}";\n'
        out += "    default: break;\n  }\n"
    out += "  const auto sv{ toString(value) };\n"
    out += '  return sv ? std::string{ *sv } : std::string{ "Invalid" };\n}\n'

    out += f"""
template<>
inline std::optional<{name}> fromString<{name}>(std::string_view str) noexcept {{
"""
    for value_name, _ in values:
        out += f'  if (str == "{value_name}") return {name}::{value_name};\n'
    for alias_str, enum_name in alias_entries:
        out += f'  if (str == "{alias_str}") return {name}::{enum_name};\n'
    out += "  return std::nullopt;\n}\n"

    out += f"""
template<>
inline std::optional<{name}> fromInt<{name}>({ut} value) noexcept {{
  switch (value) {{
"""
    for value_name, value_int in values:
        out += f"    case {value_int}: return {name}::{value_name};\n"
    out += "    default: return std::nullopt;\n  }\n}\n"

    out += f"""
inline {ut} toInt({name} value) noexcept {{
  return static_cast<{ut}>(value);
}}
"""

    listed = "".join(f"    {name}::{value_name},\n" for value_name, _ in values)
    out += f"""
template<>
constexpr auto allValues<{name}>() noexcept {{
  return std::array<{name}, {len(values)}>{{
{listed}  }};
}}
"""

    # Group definitions
    if groups:
        out += "\n// Classifiers\n"
        for fn_name, members in groups.items():
            conditions = " ||\n         ".join(f"value == {name}::{m}" for m in members)
            out += (
                f"inline bool {fn_name}({name} value) noexcept {{\n"
                f"  return {conditions};\n"
                f"}}\n"
                f"template<typename T, typename> inline bool {fn_name}(T value) noexcept {{\n"
                f"  const auto e = fromInt<{name}>(static_cast<{ut}>(value));\n"
                f"  return e.has_value() && {fn_name}(*e);\n"
                f"}}\n"
            )
            if fn_name.startswith('is') and fn_name[2:3].isupper():
                getter_name = 'get' + fn_name[2:]
                members_init = ", ".join(f"toInt({name}::{m})" for m in members)
                out += (
                    f"inline const std::set<{ut}>& {getter_name}() noexcept {{\n"
                    f"  static const std::set<{ut}> s{{ {members_init} }};\n"
                    f"  return s;\n"
                    f"}}\n"
                )

    # Set-group definitions
    if set_groups:
        out += "\n// Set helpers\n"
        for fn_name, members in set_groups.items():
            camel_fn = camel(fn_name)
            members_init = ", ".join(f"toInt({name}::{m})" for m in members)
            out += (
                f"inline const std::set<{ut}>& {camel_fn}() noexcept {{\n"
                f"  static const std::set<{ut}> s{{ {members_init} }};\n"
                f"  return s;\n"
                f"}}\n"
            )

    # getPotTypeStr definition
    if pot_type:
        out += f"\ninline std::string getPotTypeStr({name} value) noexcept {{\n"
        out += "  switch (value) {\n"
        for pot_name, members in pot_type.items():
            for m in members:
                out += f"    case {name}::{m}:\n"
            out += f'      return "{pot_name}";\n'
        out += "    default: return {};\n  }\n}\n"

    out += f"\n}} // namespace {namespace}\n"
    out += library_from_int_hook(name, namespace)
    return out


def run(spec: str, out_dir: str, namespace: str = "boxpp") -> None:
    """Generate <Name>.hpp for one enum spec into out_dir."""
    name, description, values, groups, set_groups, pot_type, str_aliases = parse_enum_yaml(str(spec))
    if not name:
        raise SpecError(f"{spec}: an enum spec has a `name:`")
    if not values:
        raise SpecError(f"{spec}: an enum spec has `values:`")
    header_path = os.path.join(str(out_dir), f"{name}.hpp")
    write_file(header_path, generate_enum_header(Path(spec).name, name, description, values, groups, set_groups,
                                                 pot_type, str_aliases, namespace))
    print(f"Generated: {header_path}")
