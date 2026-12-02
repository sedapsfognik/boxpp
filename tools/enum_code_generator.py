#!/usr/bin/env python3

"""boxpp enum C++ code generator.

This script reads a YAML file with enum definition and generates a C++ enum class.

YAML format:
    name: EnumName
    type: integer_enum          # or string_enum
    description: Description of the enum
    values:
      - ValueName1: 0
      - ValueName2: 1
    groups:                     # optional — generates inline bool is<Name>() helpers
      isCashGameType:
        - ValueName1
    set_groups:                 # optional — generates get_<name>() returning const std::set<underlying>&
      get_cash_game_types:
        - NlhCash
        - PloCash
    pot_type:                   # optional — generates get_pot_type_str() switch
      Holdem:
        - NlhCash
      Omaha:
        - PloCash
    string_aliases:             # optional — extra from_string() entries and to_string_std() overrides
      Invalid:
        - "None"

Usage:
    enum_code_generator.py <enum.yaml> <output_dir>

Output:
    - <EnumName>.hpp (enum class definition)
"""

import os
import sys
import yaml
from typing import Dict, List, Tuple, Optional


GENERATED_NAMESPACE_DEFAULT = "boxpp"


def pop_namespace_arg(argv: List[str]) -> Tuple[List[str], str]:
    """Strip `--namespace=<ns>` / `--namespace <ns>` from argv.

    Generated code goes into the project's own C++ namespace; boxpp's own specs
    (runtime settings, tests) use the default, `boxpp`.
    """
    rest: List[str] = []
    ns = GENERATED_NAMESPACE_DEFAULT
    i = 0
    while i < len(argv):
        arg = argv[i]
        if arg.startswith("--namespace="):
            ns = arg.split("=", 1)[1]
        elif arg == "--namespace" and i + 1 < len(argv):
            ns = argv[i + 1]
            i += 1
        else:
            rest.append(arg)
        i += 1
    return rest, ns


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
        "template<typename T> std::optional<T> fromInt(std::underlying_type_t<T> value);\n"
        "template<>\n"
        f"inline std::optional<{ns}::{name}> fromInt<{ns}::{name}>(std::underlying_type_t<{ns}::{name}> value) {{\n"
        f"  return {ns}::fromInt<{ns}::{name}>(value);\n"
        "}\n"
        "} // namespace boxpp\n"
    )


def parse_enum_yaml(yaml_path: str):
    """Parse enum YAML and return a data dict with all sections."""
    with open(yaml_path, 'r') as f:
        data = yaml.safe_load(f)

    name = data.get('name', '')
    description = data.get('description', '')

    spec_type = data.get('type', '')
    if spec_type not in ('integer_enum', 'string_enum'):
        print(f"Error: '{yaml_path}' is not a valid enum spec (type must be "
              f"'integer_enum' or 'string_enum', got '{spec_type}')",
              file=sys.stderr)
        sys.exit(1)

    values = []
    for item in data.get('values', []):
        if isinstance(item, dict):
            for key, val in item.items():
                values.append((key, int(val)))
        elif isinstance(item, str):
            values.append((item, len(values)))

    def _parse_dict_of_lists(key):
        result = {}
        raw = data.get(key, {})
        if isinstance(raw, dict):
            for k, v in raw.items():
                if isinstance(v, list):
                    result[k] = [str(m) for m in v]
        return result

    groups      = _parse_dict_of_lists('groups')
    set_groups  = _parse_dict_of_lists('set_groups')
    pot_type    = _parse_dict_of_lists('pot_type')
    str_aliases = _parse_dict_of_lists('string_aliases')  # {EnumName: [alias, ...]}

    return name, description, values, groups, set_groups, pot_type, str_aliases


def snake_to_camel(s: str) -> str:
    """Convert snake_case to camelCase."""
    parts = s.split('_')
    return parts[0] + ''.join(p.capitalize() for p in parts[1:])


def generate_group_declarations(name: str, groups: Dict[str, List[str]]) -> str:
    """Emit forward declarations for all group bool-classifiers and set-getters."""
    if not groups:
        return ""
    lines = ["\n// ── Group function declarations ─────────────────────────────────────────"]
    for fn_name in groups:
        lines.append(f"inline bool {fn_name}({name} value) noexcept;")
        if fn_name.startswith('is') and fn_name[2:3].isupper():
            getter_name = 'get' + fn_name[2:]
            lines.append(f"inline const std::set<u_t>& {getter_name}();")
    return "\n".join(lines) + "\n"


def generate_group_definitions(name: str, groups: Dict[str, List[str]]) -> str:
    """Emit definitions for all group bool-classifiers and set-getters."""
    if not groups:
        return ""
    lines = ["\n// ── Group function definitions ──────────────────────────────────────────"]
    for fn_name, members in groups.items():
        # bool classifier: isXxx()
        conditions = " ||\n         ".join(f"value == {name}::{m}" for m in members)
        lines.append(
            f"inline bool {fn_name}({name} value) noexcept {{\n"
            f"  return {conditions};\n"
            f"}}"
        )
        # set getter: getXxx() — derived by replacing leading 'is' with 'get'
        if fn_name.startswith('is') and fn_name[2:3].isupper():
            getter_name = 'get' + fn_name[2:]
            members_init = ", ".join(f"toInt({name}::{m})" for m in members)
            lines.append(
                f"inline const std::set<u_t>& {getter_name}() {{\n"
                f"  static const std::set<u_t> s{{ {members_init} }};\n"
                f"  return s;\n"
                f"}}"
            )
    return "\n".join(lines) + "\n"


def generate_set_group_functions(name: str, set_groups: Dict[str, List[str]]) -> str:
    """Legacy: kept for backwards compat but no longer used when groups covers all cases."""
    if not set_groups:
        return ""
    lines = ["\n// Set helpers (generated from 'set_groups' in spec)"]
    for fn_name, members in set_groups.items():
        camel_fn = snake_to_camel(fn_name)
        members_init = ", ".join(f"toInt({name}::{m})" for m in members)
        lines.append(
            f"inline const std::set<u_t>& {camel_fn}() {{\n"
            f"  static const std::set<u_t> s{{ {members_init} }};\n"
            f"  return s;\n"
            f"}}"
        )
    return "\n".join(lines) + "\n"


def generate_pot_type_function(name: str, pot_type: Dict[str, List[str]]) -> str:
    if not pot_type:
        return ""
    lines = ["\n// Pot type string (generated from 'pot_type' in spec)"]
    lines.append(f"inline std::string getPotTypeStr({name} value) {{")
    lines.append("  switch (value) {")
    for pot_name, members in pot_type.items():
        for m in members:
            lines.append(f"    case {name}::{m}:")
        lines.append(f'      return "{pot_name}";')
    lines.append("    default: return {};")
    lines.append("  }")
    lines.append("}")
    return "\n".join(lines) + "\n"


def generate_enum_header(name: str, description: str, values: List[Tuple[str, int]],
                         groups, set_groups, pot_type, str_aliases,
                         namespace: str = GENERATED_NAMESPACE_DEFAULT) -> str:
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

    # ═══════════════════════════════════════════════════════════════════════════
    # FILE HEADER + ENUM DEFINITION
    # ═══════════════════════════════════════════════════════════════════════════
    out = f"""#pragma once

#include <string>
#include <string_view>
#include <cstdint>
#include <optional>
#include <type_traits>{set_include}

namespace {namespace} {{

/**
 * @brief {description}
 */
enum class {name} : uint8_t {{
"""
    for value_name, value_int in values:
        out += f"  {value_name} = {value_int},\n"
    out += f"}}; // enum class {name}\n"

    out += f"\nusing u_t = std::underlying_type_t<{name}>;\n"

    # ═══════════════════════════════════════════════════════════════════════════
    # DECLARATIONS
    # ═══════════════════════════════════════════════════════════════════════════
    out += f"""
// ─────────────────────────────────────────────────────────────────────────────
// Declarations
// ─────────────────────────────────────────────────────────────────────────────

// Conversion
inline std::optional<std::string_view> toString({name} value);
inline std::string                     toStringStd({name} value);
inline u_t                             toInt({name} value) noexcept;
"""

    # Template declarations (must stay in declarations)
    out += f"""
// Templates (must be declared before use)
template<typename T> std::optional<T> fromString(std::string_view str);
template<typename T> std::optional<T> fromInt(std::underlying_type_t<T> value);
"""

    # Group + set-group declarations
    if groups:
        out += "\n// Classifiers\n"
        for fn_name in groups:
            out += f"inline bool {fn_name}({name} value) noexcept;\n"
            out += f"template<typename T, typename = std::enable_if_t<std::is_integral_v<T>>> inline bool {fn_name}(T value) noexcept;\n"
            if fn_name.startswith('is') and fn_name[2:3].isupper():
                getter_name = 'get' + fn_name[2:]
                out += f"inline const std::set<u_t>& {getter_name}();\n"
    if set_groups:
        out += "\n// Set helpers\n"
        for fn_name in set_groups:
            camel_fn = snake_to_camel(fn_name)
            out += f"inline const std::set<u_t>& {camel_fn}();\n"
    if pot_type:
        out += f"\ninline std::string getPotTypeStr({name} value);\n"

    # ═══════════════════════════════════════════════════════════════════════════
    # DEFINITIONS
    # ═══════════════════════════════════════════════════════════════════════════
    out += f"""
// ─────────────────────────────────────────────────────────────────────────────
// Definitions
// ─────────────────────────────────────────────────────────────────────────────

inline std::optional<std::string_view> toString({name} value) {{
  switch (value) {{
"""
    for value_name, _ in values:
        out += f'    case {name}::{value_name}: return "{value_name}";\n'
    out += "    default: return std::nullopt;\n  }\n}\n"

    out += f"\ninline std::string toStringStd({name} value) {{\n"
    if alias_display:
        out += "  switch (value) {\n"
        for enum_name, alias_str in alias_display.items():
            out += f'    case {name}::{enum_name}: return "{alias_str}";\n'
        out += "    default: break;\n  }\n"
    out += "  const auto sv{ toString(value) };\n"
    out += '  return sv ? std::string{ *sv } : std::string{ "Invalid" };\n}\n'

    out += f"""
template<>
inline std::optional<{name}> fromString<{name}>(std::string_view str) {{
"""
    for value_name, _ in values:
        out += f'  if (str == "{value_name}") return {name}::{value_name};\n'
    for alias_str, enum_name in alias_entries:
        out += f'  if (str == "{alias_str}") return {name}::{enum_name};\n'
    out += "  return std::nullopt;\n}\n"

    out += f"""
template<>
inline std::optional<{name}> fromInt<{name}>(u_t value) {{
  switch (value) {{
"""
    for value_name, value_int in values:
        out += f"    case {value_int}: return {name}::{value_name};\n"
    out += "    default: return std::nullopt;\n  }\n}\n"

    out += f"""
inline u_t toInt({name} value) noexcept {{
  return static_cast<u_t>(value);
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
                f"  auto e = fromInt<{name}>(static_cast<u_t>(value));\n"
                f"  return e.has_value() && {fn_name}(*e);\n"
                f"}}\n"
            )
            if fn_name.startswith('is') and fn_name[2:3].isupper():
                getter_name = 'get' + fn_name[2:]
                members_init = ", ".join(f"toInt({name}::{m})" for m in members)
                out += (
                    f"inline const std::set<u_t>& {getter_name}() {{\n"
                    f"  static const std::set<u_t> s{{ {members_init} }};\n"
                    f"  return s;\n"
                    f"}}\n"
                )

    # Set-group definitions
    if set_groups:
        out += "\n// Set helpers\n"
        for fn_name, members in set_groups.items():
            camel_fn = snake_to_camel(fn_name)
            members_init = ", ".join(f"toInt({name}::{m})" for m in members)
            out += (
                f"inline const std::set<u_t>& {camel_fn}() {{\n"
                f"  static const std::set<u_t> s{{ {members_init} }};\n"
                f"  return s;\n"
                f"}}\n"
            )

    # getPotTypeStr definition
    if pot_type:
        out += f"\ninline std::string getPotTypeStr({name} value) {{\n"
        out += "  switch (value) {\n"
        for pot_name, members in pot_type.items():
            for m in members:
                out += f"    case {name}::{m}:\n"
            out += f'      return "{pot_name}";\n'
        out += "    default: return {};\n  }\n}\n"

    out += f"\n}} // namespace {namespace}\n"
    out += library_from_int_hook(name, namespace)
    return out


def main():
    argv, namespace = pop_namespace_arg(sys.argv)
    if len(argv) != 3:
        print(f"Usage: {argv[0]} <enum.yaml> <output_dir> [--namespace=<ns>]", file=sys.stderr)
        sys.exit(1)

    yaml_path = argv[1]
    output_dir = argv[2]

    name, description, values, groups, set_groups, pot_type, str_aliases = parse_enum_yaml(yaml_path)

    if not name:
        print("Error: 'name' field is required in YAML", file=sys.stderr)
        sys.exit(1)
    if not values:
        print("Error: 'values' field is required in YAML", file=sys.stderr)
        sys.exit(1)

    header_content = generate_enum_header(name, description, values, groups, set_groups, pot_type, str_aliases,
                                          namespace)

    os.makedirs(output_dir, exist_ok=True)
    header_path = os.path.join(output_dir, f"{name}.hpp")
    with open(header_path, 'w') as f:
        f.write(header_content)

    print(f"Generated: {header_path}")


if __name__ == "__main__":
    main()
