"""C++ enums, from enum specs (the grammar is in spec/enums.py).

    boxpp enums <enum.yaml>... -o <dir> [--namespace <ns>] [--list]

Every enum gets three files, and a fourth pair when its spec groups values:

    <Name>.hpp              the `enum class`, alone
    <Name>Conversions.hpp   toString, toStringStd, toInt, and its specializations of boxpp's
    <Name>Conversions.cpp   fromString<E>, fromInt<E>, allValues<E> (<boxpp/EnumConversions.hpp>)
    <Name>Groups.hpp        the spec's `groups:` (is<Group>(value), get<Group>()),
    <Name>Groups.cpp        `set_groups:` and `pot_type:` (only when the spec has one of them)

fromString, fromInt and allValues are boxpp's templates; an enum generated in another namespace
(`--namespace ledger_api`) names them there too (`using boxpp::fromInt;`), so
`ledger_api::fromInt<Currency>(…)` and `boxpp::fromInt<Currency>(…)` are the same function.
`--list` prints the files each spec makes, without writing them (CMake compiles the .cpp files).
"""

import os
import textwrap
from pathlib import Path
from typing import Dict, List, Tuple

import yaml

from boxpp_codegen.common.output import banner, write_file
from boxpp_codegen.common.errors import SpecError
from boxpp_codegen.common.naming import camel
from boxpp_codegen.spec.enums import enum_values, parse_enum_yaml


def underlying_type(name: str, numbers: List[int]) -> str:
    """The smallest integer type that holds every value (unsigned unless one is negative)."""
    low, high = min(numbers), max(numbers)
    for bits in (8, 16, 32, 64):
        if low >= 0 and high < 2 ** bits:
            return f"uint{bits}_t"
        if low >= -(2 ** (bits - 1)) and high < 2 ** (bits - 1):
            return f"int{bits}_t"
    raise SystemExit(f"Error: enum '{name}' has a value outside the 64-bit range")


class EnumSpec:
    """One enum spec, read by spec/enums.py: what every file of the enum is made from."""

    def __init__(self, path: str, namespace: str):
        (self.name, self.description, self.values, self.groups, self.set_groups, self.pot_type,
         self.string_aliases) = parse_enum_yaml(path)
        # A mapped string_enum value (`Name: "wire"`) is spelled only by its wire string.
        with open(path, "r", encoding="utf-8") as spec_file:
            _, self.wire = enum_values(yaml.safe_load(spec_file) or {}, path)
        if not self.name:
            raise SpecError(f"{path}: an enum spec has a `name:`")
        if not self.values:
            raise SpecError(f"{path}: an enum spec has `values:`")
        self.source = Path(path).name
        self.namespace = namespace
        self.underlying = underlying_type(self.name, [number for _, number in self.values])

    @property
    def has_groups(self) -> bool:
        return bool(self.groups or self.set_groups or self.pot_type)

    @property
    def qualified(self) -> str:
        """The enum as boxpp's specializations name it: ns::Name."""
        return f"{self.namespace}::{self.name}"

    def file_names(self) -> List[str]:
        names = [f"{self.name}.hpp", f"{self.name}Conversions.hpp", f"{self.name}Conversions.cpp"]
        if self.has_groups:
            names += [f"{self.name}Groups.hpp", f"{self.name}Groups.cpp"]
        return names


def _group_getter(group: str) -> str:
    """isCashGameType -> getCashGameType: the group's values as numbers (only for an `is<Group>` name)."""
    return "get" + group[2:] if group.startswith("is") and group[2:3].isupper() else ""


def _doc_comment(text: str) -> str:
    """The spec's description as `///` lines of at most 100 characters."""
    lines = [wrapped for paragraph in str(text or "").strip().splitlines()
             for wrapped in (textwrap.wrap(paragraph, 96) or [""])]
    return "".join(f"/// {line}".rstrip() + "\n" for line in lines)


def generate_enum_header(spec: EnumSpec) -> str:
    """<Name>.hpp: the enum class, alone."""
    values = "".join(f"  {value_name} = {number},\n" for value_name, number in spec.values)
    return f"""{banner("enums", spec.source)}
#pragma once

#include <cstdint>

namespace {spec.namespace}
{{

{_doc_comment(spec.description)}enum class {spec.name} : {spec.underlying}
{{
{values}}};

}} // namespace {spec.namespace}
"""


def generate_conversions_header(spec: EnumSpec) -> str:
    """<Name>Conversions.hpp: the enum's own conversions, and its specializations of boxpp's."""
    name, ns, qualified, underlying = spec.name, spec.namespace, spec.qualified, spec.underlying
    shared_names = ""
    if ns != "boxpp":
        shared_names = f"""
namespace {ns}
{{

// boxpp's templates, by this namespace too: {ns}::fromInt<{name}> is boxpp::fromInt<{name}>.
using boxpp::allValues;
using boxpp::fromInt;
using boxpp::fromString;

}} // namespace {ns}
"""
    return f"""{banner("enums", spec.source)}
#pragma once

#include "{name}.hpp"

#include <boxpp/EnumConversions.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {ns}
{{

/// The value's text: its name in the spec, or its wire string when the spec maps it
/// (`Name: "wire"`); std::nullopt for a number the enum doesn't have.
std::optional<std::string_view> toString({name} value) noexcept;

/// The value's text (its first string alias, when it has one), or "Invalid".
std::string toStringStd({name} value) noexcept;

/// The value's number.
{underlying} toInt({name} value) noexcept;

}} // namespace {ns}

namespace boxpp
{{

template<>
std::optional<{qualified}> fromString<{qualified}>(std::string_view text) noexcept;

template<>
std::optional<{qualified}> fromInt<{qualified}>({underlying} value) noexcept;

template<>
std::vector<{qualified}> allValues<{qualified}>() noexcept;

}} // namespace boxpp
{shared_names}"""


def generate_conversions_impl(spec: EnumSpec) -> str:
    """<Name>Conversions.cpp: the conversions, as switches over the spec's values."""
    name, ns, qualified, underlying = spec.name, spec.namespace, spec.qualified, spec.underlying
    alias_display: Dict[str, str] = {}  # value name -> the name toStringStd gives it
    alias_entries: List[Tuple[str, str]] = []  # (alias, value name): more names fromString reads
    for value_name, aliases in spec.string_aliases.items():
        if aliases:
            alias_display[value_name] = aliases[0]
            alias_entries += [(alias, value_name) for alias in aliases]

    spelled = {value_name: spec.wire.get(value_name, value_name) for value_name, _ in spec.values}
    names = "".join(f'    case {name}::{value_name}:\n      return "{spelled[value_name]}";\n' for value_name, _ in spec.values)
    displayed = ""
    if alias_display:
        cases = "".join(f'    case {name}::{value_name}:\n      return "{alias}";\n'
                        for value_name, alias in alias_display.items())
        displayed = f"  switch (value)\n  {{\n{cases}    default:\n      break;\n  }}\n"
    read_names = "".join(f'  if (text == "{spelled[value_name]}")\n  {{\n    return {qualified}::{value_name};\n  }}\n'
                         for value_name, _ in spec.values)
    read_names += "".join(f'  if (text == "{alias}")\n  {{\n    return {qualified}::{value_name};\n  }}\n'
                          for alias, value_name in alias_entries if alias != spelled[value_name])
    numbers = "".join(f"    case {number}:\n      return {qualified}::{value_name};\n" for value_name, number in spec.values)
    listed = "".join(f"    {qualified}::{value_name},\n" for value_name, _ in spec.values)
    return f"""{banner("enums", spec.source)}
#include "{name}Conversions.hpp"

namespace {ns}
{{

std::optional<std::string_view> toString({name} value) noexcept
{{
  switch (value)
  {{
{names}    default:
      return std::nullopt;
  }}
}}

std::string toStringStd({name} value) noexcept
{{
{displayed}  const std::optional<std::string_view> text = toString(value);
  return text ? std::string(*text) : std::string("Invalid");
}}

{underlying} toInt({name} value) noexcept
{{
  return static_cast<{underlying}>(value);
}}

}} // namespace {ns}

namespace boxpp
{{

template<>
std::optional<{qualified}> fromString<{qualified}>(std::string_view text) noexcept
{{
{read_names}  return std::nullopt;
}}

template<>
std::optional<{qualified}> fromInt<{qualified}>({underlying} value) noexcept
{{
  switch (value)
  {{
{numbers}    default:
      return std::nullopt;
  }}
}}

template<>
std::vector<{qualified}> allValues<{qualified}>() noexcept
{{
  return {{
{listed}  }};
}}

}} // namespace boxpp
"""


def generate_groups_header(spec: EnumSpec) -> str:
    """<Name>Groups.hpp: the spec's groups of values, declared."""
    name, ns, underlying = spec.name, spec.namespace, spec.underlying
    declarations: List[str] = []
    for group, members in spec.groups.items():
        declarations.append(f"/// Whether the value is one of: {', '.join(members)}.\n"
                            f"bool {group}({name} value) noexcept;\n"
                            f"/// The same for a raw number (false for a number the enum doesn't have).\n"
                            f"bool {group}({underlying} value) noexcept;\n")
        getter = _group_getter(group)
        if getter:
            declarations.append(f"/// The numbers of {group}'s values.\n"
                                f"const std::set<{underlying}>& {getter}() noexcept;\n")
    for group, members in spec.set_groups.items():
        declarations.append(f"/// The numbers of: {', '.join(members)}.\n"
                            f"const std::set<{underlying}>& {camel(group)}() noexcept;\n")
    if spec.pot_type:
        declarations.append(f"/// The pot type a value belongs to ({', '.join(spec.pot_type)}), or \"\".\n"
                            f"std::string getPotTypeStr({name} value) noexcept;\n")
    return f"""{banner("enums", spec.source)}
#pragma once

#include "{name}.hpp"

#include <cstdint>
#include <set>
#include <string>

namespace {ns}
{{

{chr(10).join(declarations)}
}} // namespace {ns}
"""


def generate_groups_impl(spec: EnumSpec) -> str:
    """<Name>Groups.cpp: the groups, from the spec's lists."""
    name, ns, underlying = spec.name, spec.namespace, spec.underlying
    definitions: List[str] = []
    for group, members in spec.groups.items():
        conditions = " ||\n         ".join(f"value == {name}::{member}" for member in members)
        definitions.append(f"bool {group}({name} value) noexcept\n{{\n  return {conditions};\n}}\n\n"
                           f"bool {group}({underlying} value) noexcept\n{{\n"
                           f"  const std::optional<{name}> known = fromInt<{name}>(value);\n"
                           f"  return known.has_value() && {group}(*known);\n}}\n")
        getter = _group_getter(group)
        if getter:
            numbers = ", ".join(f"toInt({name}::{member})" for member in members)
            definitions.append(f"const std::set<{underlying}>& {getter}() noexcept\n{{\n"
                               f"  static const std::set<{underlying}> numbers{{{numbers}}};\n"
                               f"  return numbers;\n}}\n")
    for group, members in spec.set_groups.items():
        numbers = ", ".join(f"toInt({name}::{member})" for member in members)
        definitions.append(f"const std::set<{underlying}>& {camel(group)}() noexcept\n{{\n"
                           f"  static const std::set<{underlying}> numbers{{{numbers}}};\n"
                           f"  return numbers;\n}}\n")
    if spec.pot_type:
        cases = "".join("".join(f"    case {name}::{member}:\n" for member in members) + f'      return "{pot}";\n'
                        for pot, members in spec.pot_type.items())
        definitions.append(f"std::string getPotTypeStr({name} value) noexcept\n{{\n  switch (value)\n  {{\n{cases}"
                           f"    default:\n      return {{}};\n  }}\n}}\n")
    return f"""{banner("enums", spec.source)}
#include "{name}Groups.hpp"

#include "{name}Conversions.hpp"

#include <optional>

namespace {ns}
{{

{chr(10).join(definitions)}
}} // namespace {ns}
"""


def write_enum(spec_path: str, out_dir: str, namespace: str = "boxpp") -> None:
    """Every file of one enum spec, into out_dir."""
    spec = EnumSpec(str(spec_path), namespace)
    contents = {
        f"{spec.name}.hpp": generate_enum_header(spec),
        f"{spec.name}Conversions.hpp": generate_conversions_header(spec),
        f"{spec.name}Conversions.cpp": generate_conversions_impl(spec),
    }
    if spec.has_groups:
        contents[f"{spec.name}Groups.hpp"] = generate_groups_header(spec)
        contents[f"{spec.name}Groups.cpp"] = generate_groups_impl(spec)
    for file_name in spec.file_names():
        path = os.path.join(str(out_dir), file_name)
        write_file(path, contents[file_name])
        print(f"Generated: {path}")


def run(spec: str, out_dir: str, namespace: str = "boxpp", list_only: bool = False) -> None:
    """One enum spec into out_dir; list_only prints the files instead of writing them."""
    if list_only:
        for file_name in EnumSpec(str(spec), namespace).file_names():
            print(os.path.join(str(out_dir), file_name))
        return
    write_enum(spec, out_dir, namespace)
