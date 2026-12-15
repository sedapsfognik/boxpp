"""Enum specs (`type: integer_enum | string_enum`): the one reader every generator uses.

The grammar:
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

A string_enum whose wire strings aren't PascalCase names maps each name to its string instead:
    values:
      AsyncFormResponse: "async-form-response"
      StatusResponse: "status-response"
The name is only the C++ value; the string is the value's one spelling everywhere: toString(),
toStringStd(), fromString() and a model field read and write it, never the name. An integer_enum
keeps the list form.
"""

from __future__ import annotations

import os
from typing import List, Optional, Tuple

import yaml

from ..common.errors import SpecError


def parse_enum_yaml(yaml_path: str):
    """Parse enum YAML and return a data dict with all sections."""
    with open(yaml_path, 'r', encoding='utf-8') as f:
        data = yaml.safe_load(f)

    name = data.get('name', '')
    description = data.get('description', '')

    spec_type = data.get('type', '')
    if spec_type not in ('integer_enum', 'string_enum'):
        raise SpecError(f"{yaml_path}: not an enum spec (type must be 'integer_enum' or 'string_enum', "
                        f"got '{spec_type}')")

    values, mapped = enum_values(data, yaml_path)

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
    for value_name, wire in mapped.items():
        # The mapped string comes first: it is the one toStringStd() writes.
        str_aliases[value_name] = [wire] + [a for a in str_aliases.get(value_name, []) if a != wire]

    return name, description, values, groups, set_groups, pot_type, str_aliases


def enum_values(data: dict, where: str):
    """The values of an enum spec, `[(name, number)]` in the spec's order, and the wire string of each
    mapped name of a string_enum (`values: {Name: "wire"}`), `{name: wire}`."""
    raw = data.get('values') or []
    values: List[Tuple[str, int]] = []
    mapped = {}
    if isinstance(raw, dict):
        if data.get('type') != 'string_enum':
            raise SpecError(f"{where}: `values:` as a mapping (Name: \"wire string\") is for a string_enum; "
                            f"an integer_enum lists them: `values: [- Name: 0]`")
        for key, wire in raw.items():
            if not isinstance(wire, str) or not wire:
                raise SpecError(f"{where}: value {key} maps to {wire!r}: write its wire string, "
                                f"`{key}: \"its-wire-string\"`")
            values.append((str(key), len(values)))
            mapped[str(key)] = wire
        return values, mapped
    for item in raw:
        if isinstance(item, dict):
            for key, val in item.items():
                values.append((key, int(val)))
        elif isinstance(item, str):
            values.append((item, len(values)))
    return values, mapped


def find_enum_spec(enum_name: str, schema_path: str) -> Optional[Tuple[str, List[str]]]:
    """The enum spec a field type names: (kind, the strings it reads from).

    The strings are every value name plus every `string_aliases` entry — what
    the generated fromString() accepts — so a string_enum field validates
    against exactly them.
    """
    if not enum_name or not schema_path:
        return None
    schema_dir = os.path.dirname(schema_path)
    spec_root = os.path.dirname(schema_dir)
    candidates = [
        os.path.join(spec_root, "enums", f"{enum_name}.yaml"),
        os.path.join(schema_dir, "enums", f"{enum_name}.yaml"),
        os.path.join(os.path.dirname(spec_root), "enums", f"{enum_name}.yaml"),
    ]
    for enum_path in candidates:
        if not os.path.exists(enum_path):
            continue
        try:
            with open(enum_path, "r", encoding="utf-8") as ef:
                data = yaml.safe_load(ef)
            spec_type = data.get("type", "") if isinstance(data, dict) else ""
        except Exception:
            continue
        if spec_type in ("integer_enum", "string_enum"):
            values, mapped = enum_values(data, enum_path)
            # A mapped value is read only as its wire string, never as its C++ name.
            strings: List[str] = [mapped.get(value_name, value_name) for value_name, _ in values]
            for aliases in (data.get("string_aliases") or {}).values():
                strings.extend(aliases or [])
            return spec_type, [str(v) for v in strings]
    return None
