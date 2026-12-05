"""Legacy `type: external` specs — read into the type registry (spec/types.py).

New code declares a derived type with a `cpp:` representation instead.
"""

from __future__ import annotations

import os
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List

import yaml

from .primitives import FLOAT_PRIMITIVES, INTEGER_PRIMITIVES


@dataclass
class ExternalTypeInfo:
    """Describes an external (non-generated) type loaded from spec/external/."""
    name: str               # short name used in model specs (e.g. "ms")
    transport_type: str     # boxpp primitive used on the wire (e.g. "i64")
    gen_type: str           # C++ type name (e.g. "std::chrono::milliseconds")
    wrap: str               # expression to wrap transport → gen_type, {value} placeholder
    unwrap: str             # expression to unwrap gen_type → transport, {value} placeholder
    include: str            # C++ include directive content (e.g. '<chrono>')
    description: str = ""


# Primitives that are valid as transport_type
VALID_TRANSPORT_TYPES = INTEGER_PRIMITIVES | FLOAT_PRIMITIVES | {"string", "bool"}


def load_external_types(external_dir: str) -> Dict[str, ExternalTypeInfo]:
    """Load all external type definitions from a directory of YAML files.

    Each YAML file must have:
        name: <short_name>
        type: external
        transport_type: <primitive>
        cpp:
          gen_type: <C++ type>
          wrap: "<expression with {value}>"
          unwrap: "<expression with {value}>"
          include: "<header>"

    Returns a dict keyed by the external type's name.
    """
    registry: Dict[str, ExternalTypeInfo] = {}
    ext_path = Path(external_dir)
    if not ext_path.is_dir():
        return registry

    for dirpath, _dirnames, filenames in sorted(os.walk(ext_path)):
        for fname in sorted(filenames):
            if not fname.endswith((".yaml", ".yml")):
                continue
            yaml_file = Path(dirpath) / fname
            try:
                data = yaml.safe_load(yaml_file.read_text(encoding="utf-8"))
            except Exception as exc:
                print(f"WARNING: Failed to parse {yaml_file}: {exc}", file=sys.stderr)
                continue

            if not isinstance(data, dict):
                continue
            if data.get("type") != "external":
                continue

            name = data.get("name", "")
            transport = data.get("transport_type", "")
            cpp = data.get("cpp", {})
            if not isinstance(cpp, dict):
                print(f"WARNING: {yaml_file}: 'cpp' must be a mapping", file=sys.stderr)
                continue

            info = ExternalTypeInfo(
                name=name,
                transport_type=transport,
                gen_type=cpp.get("gen_type", ""),
                wrap=cpp.get("wrap", ""),
                unwrap=cpp.get("unwrap", ""),
                include=cpp.get("include", ""),
                description=data.get("description", ""),
            )

            # Validate
            errors: List[str] = []
            if not name:
                errors.append("missing 'name'")
            if not transport:
                errors.append("missing 'transport_type'")
            elif transport not in VALID_TRANSPORT_TYPES:
                errors.append(f"transport_type '{transport}' is not a valid primitive "
                              f"(expected one of: {', '.join(sorted(VALID_TRANSPORT_TYPES))})")
            if not info.gen_type:
                errors.append("missing 'cpp.gen_type'")
            if not info.wrap or "{value}" not in info.wrap:
                errors.append("missing or invalid 'cpp.wrap' (must contain {value} placeholder)")
            if not info.unwrap or "{value}" not in info.unwrap:
                errors.append("missing or invalid 'cpp.unwrap' (must contain {value} placeholder)")

            if errors:
                print(f"WARNING: {yaml_file}: {'; '.join(errors)}", file=sys.stderr)
                continue

            registry[name] = info

    return registry
