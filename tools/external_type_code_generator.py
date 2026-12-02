#!/usr/bin/env python3

"""External type registry for boxpp code generators.

Loads external type definitions from YAML specs (type: external) and provides
a registry that other generators (model_validator, proto) use to resolve
non-generated types like std::chrono::milliseconds.

External types are NOT generated — they already exist in C++ libraries.
This module only provides the metadata needed for other generators to:
  - Use the correct C++ type (gen_type) in generated model fields
  - Read/write via the transport type on the wire (transport_type)
  - Wrap/unwrap between transport and gen_type at serialization boundaries
  - Emit the correct #include directive

Usage as module:
    from external_type_code_generator import ExternalTypeInfo, load_external_types

    registry = load_external_types("/path/to/spec/external")
    info = registry.get("ms")  # ExternalTypeInfo for milliseconds

Usage as CLI (validation):
    python3 external_type_code_generator.py /path/to/spec/external
"""

from __future__ import annotations

__version__ = "1.0"

import os
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List

import yaml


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
VALID_TRANSPORT_TYPES = {
    "i8", "i16", "i32", "i64",
    "u8", "u16", "u32", "u64",
    "f32", "f64",
    "string", "bool",
}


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


def main(argv: List[str]) -> int:
    """CLI: validate external type specs and print summary."""
    if len(argv) < 2:
        print("Usage: external_type_code_generator.py <external_spec_dir>")
        print("  Validates all external type YAML specs in the directory.")
        return 1

    external_dir = argv[1]
    ext_path = Path(external_dir)
    if not ext_path.is_dir():
        print(f"Error: directory not found: {external_dir}", file=sys.stderr)
        return 1

    registry = load_external_types(external_dir)

    if not registry:
        print("No valid external type specs found.")
        return 0

    print(f"Loaded {len(registry)} external type(s):\n")
    for name, info in sorted(registry.items()):
        print(f"  {name}:")
        print(f"    transport_type: {info.transport_type}")
        print(f"    cpp.gen_type:   {info.gen_type}")
        print(f"    cpp.wrap:       {info.wrap}")
        print(f"    cpp.unwrap:     {info.unwrap}")
        print(f"    cpp.include:    {info.include}")
        if info.description:
            print(f"    description:    {info.description}")
        print()

    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
