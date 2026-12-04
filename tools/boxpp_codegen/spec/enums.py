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
            strings: List[str] = []
            for item in data.get("values") or []:
                strings.extend(item.keys() if isinstance(item, dict) else [item])
            for aliases in (data.get("string_aliases") or {}).values():
                strings.extend(aliases or [])
            return spec_type, [str(v) for v in strings]
    return None
