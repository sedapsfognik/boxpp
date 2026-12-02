#!/usr/bin/env python3
"""qml_model_code_generator.py — generates typed QML component files from model YAML specs.

Usage:
    python3 qml_model_code_generator.py <models_spec_dir> <output_dir> \\
        [<enums_spec_dir>] [<js_output_file>]

Generates:
    <output_dir>/<ModelName>.qml   — one QtObject component per model spec
    <output_dir>/qmldir            — QML module descriptor
    <js_output_file>               — BoxppModels.js with JS factory functions (if given)

Each .qml file is a QtObject with:
  - Typed QML properties for every field in the spec
    - Plain types (i64, string, bool, …) → int / string / bool / real
    - optional<X> types                  → var  (default: undefined)
    - Named enum types (MoneyType, …)    → int
  - toBody() function that serializes to a plain JS object, skipping
    fields that are still `undefined` (i.e. optionals not set by the caller)

Import in QML:
    import "qrc:/src/qml/generated"

Usage:
    DepositPaymentParams {
        id: depParams
        amount: baseAmount
        money_type: mainMoneyConfig.moneyType
        currency: mainMoneyConfig.currency
        payment_provider_id: currentCurrencyPpData.payment_provider_id
    }
    // ... later in a JS function:
    CSC.requestDeposit(depParams.toBody(), function(result) { ... })
"""

__version__ = "1.0"

import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

from boxpp_types import TypeRegistry, load_registry_or_exit
from boxpp_models import flatten_model, is_derived_model

# Derived types travel as their root primitive; loaded in main().
_type_registry: TypeRegistry = TypeRegistry()

try:
    import yaml
except ImportError:
    print("ERROR: PyYAML is required.  pip install pyyaml")
    sys.exit(1)


# ---------------------------------------------------------------------------
# Type system helpers
# ---------------------------------------------------------------------------

# Map spec primitive type names → QML property type + JS default literal
_PRIMITIVE_MAP: Dict[str, Tuple[str, str]] = {
    "i8":      ("int",    "0"),
    "i16":     ("int",    "0"),
    "i32":     ("int",    "0"),
    "i64":     ("int",    "0"),
    "u8":      ("int",    "0"),
    "u16":     ("int",    "0"),
    "u32":     ("int",    "0"),
    "u64":     ("int",    "0"),
    "f32":     ("real",   "0.0"),
    "f64":     ("real",   "0.0"),
    "float":   ("real",   "0.0"),
    "double":  ("real",   "0.0"),
    "number":  ("real",   "0.0"),
    "string":  ("string", '""'),
    "bool":    ("bool",   "false"),
    "boolean": ("bool",   "false"),
}

# Map QML type → sensible JS default (for non-optional required fields)
_QML_DEFAULTS: Dict[str, str] = {
    "int":    "0",
    "real":   "0.0",
    "string": '""',
    "bool":   "false",
    "var":    "null",
}


def _is_optional(spec_type: str) -> bool:
    return bool(re.match(r"^optional<.+>$", spec_type.strip()))


def _unwrap_optional(spec_type: str) -> str:
    m = re.match(r"^optional<(.+)>$", spec_type.strip())
    return m.group(1).strip() if m else spec_type.strip()


def _qml_type_and_default(spec_type: str, enum_names: Set[str]) -> Tuple[str, str]:
    """Return (qml_type, default_literal) for a spec field type string.

    Optional fields always map to (var, undefined) so toBody() can detect
    them as unset.
    """
    raw = spec_type.strip()

    # optional<X> → always var / undefined so callers can leave them unset
    if _is_optional(raw):
        return "var", "undefined"

    # Check primitive table
    if raw in _PRIMITIVE_MAP:
        return _PRIMITIVE_MAP[raw]

    # Derived types (spec/types, boxpp's uuid/timestamp/…) → their root primitive
    if raw in _type_registry:
        return _PRIMITIVE_MAP[_type_registry.get(raw).root]

    # Named enum type (MoneyType, Currency, …) → int
    if raw in enum_names:
        return "int", "0"

    # Fallback: nested object / array / unknown → var
    return "var", "null"


# ---------------------------------------------------------------------------
# YAML loaders
# ---------------------------------------------------------------------------

def _load_yaml(path: Path) -> Dict:
    with path.open(encoding="utf-8") as f:
        return yaml.safe_load(f)


def _collect_enum_names(enums_dir: Optional[Path]) -> Set[str]:
    if not enums_dir or not enums_dir.is_dir():
        return set()
    names: Set[str] = set()
    for f in enums_dir.rglob("*.yaml"):
        try:
            spec = _load_yaml(f)
            n = spec.get("name")
            if n:
                names.add(str(n))
        except Exception:
            pass
    return names


# ---------------------------------------------------------------------------
# Code generation
# ---------------------------------------------------------------------------

def generate_qml_model(spec: Dict, enum_names: Set[str]) -> str:
    name: str = spec.get("name", "Unknown")
    description: str = spec.get("description", "")
    properties: Dict = spec.get("properties") or {}

    # Partition fields into required vs optional
    required_fields: List[str] = []
    optional_fields: List[str] = []
    prop_declarations: List[str] = []

    for field_name, field_spec in properties.items():
        if not isinstance(field_spec, dict):
            continue

        spec_type: str = str(field_spec.get("type", "var"))
        is_opt = _is_optional(spec_type)
        qml_type, default_val = _qml_type_and_default(spec_type, enum_names)

        prop_declarations.append(f"    property {qml_type} {field_name}: {default_val}")

        if is_opt:
            optional_fields.append(field_name)
        else:
            required_fields.append(field_name)

    # toBody() — required fields always included, optionals only when not undefined
    req_lines = "\n".join(f"            {f}: {f}," for f in required_fields)
    opt_lines = "\n".join(
        f"        if ({f} !== undefined) body.{f} = {f}" for f in optional_fields
    )

    to_body_parts = [
        "    function toBody() {",
        "        var body = {",
        req_lines,
        "        }",
    ]
    if opt_lines:
        to_body_parts.append(opt_lines)
    to_body_parts += [
        "        return body",
        "    }",
    ]
    to_body_block = "\n".join(to_body_parts)

    props_block = "\n".join(prop_declarations)
    # Blank line between properties and toBody if both exist
    separator = "\n\n" if prop_declarations else ""

    return (
        f"import QtQml 2.15\n"
        f"\n"
        f"// Auto-generated by qml_model_code_generator v{__version__} — DO NOT EDIT\n"
        f"// Source: {name}.yaml\n"
        f"//\n"
        f"// {description}\n"
        f"//\n"
        f"// Usage:\n"
        f"//   import \"qrc:/src/qml/generated\"\n"
        f"//   {name} {{ id: params; ... }}\n"
        f"//   ServiceClient.someMethod(params.toBody(), callback)\n"
        f"\n"
        f"QtObject {{\n"
        f"{props_block}"
        f"{separator}"
        f"{to_body_block}\n"
        f"}}\n"
    )


def generate_qmldir(model_names: List[str]) -> str:
    lines = [
        f"# Auto-generated by qml_model_code_generator v{__version__} — DO NOT EDIT",
        "module BoxppModels",
        "",
    ]
    for n in sorted(model_names):
        lines.append(f"{n} 1.0 {n}.qml")
    lines.append("")
    return "\n".join(lines)


# ---------------------------------------------------------------------------
# JS factory generation  (BoxppModels.js — QML-side consumption)
# ---------------------------------------------------------------------------

def _is_optional_field(spec_type: str) -> bool:
    return bool(re.match(r"^optional<.+>$", str(spec_type).strip()))


def _gen_factory(model_name: str, model_spec: Dict) -> str:
    """Generate a JS factory function for one model.

    Required fields → positional parameters.
    Optional fields → collected in trailing ``opts`` object.
    """
    properties: Dict = model_spec.get("properties") or {}
    required: List[str] = []
    optional: List[str] = []

    for field_name, field_spec in properties.items():
        if not isinstance(field_spec, dict):
            continue
        spec_type = str(field_spec.get("type", ""))
        if _is_optional_field(spec_type):
            optional.append(field_name)
        else:
            required.append(field_name)

    sig_params = required + (["opts"] if optional else [])
    req_kv     = ", ".join(f"{f}: {f}" for f in required)
    doc_req    = ", ".join(required) if required else "(none)"
    doc_opt    = ", ".join(optional) if optional else "(none)"

    lines = [
        f"// Required: {doc_req}",
        f"// Optional: {doc_opt}",
        f"function {model_name}({', '.join(sig_params)}) {{",
        f"    var body = {{ {req_kv} }}",
    ]
    if optional:
        lines.append("    if (opts !== undefined) {")
        for f in optional:
            lines.append(f"        if (opts.{f} !== undefined) body.{f} = opts.{f}")
        lines.append("    }")
    lines += [
        "    return body",
        "}",
    ]
    return "\n".join(lines)


def generate_models_js(model_names: List[str], model_specs: Dict) -> str:
    """Generate BoxppModels.js — a .pragma library JS file with one factory per model."""
    factory_blocks: List[str] = []
    for name in model_names:
        spec = model_specs.get(name)
        if spec:
            factory_blocks.append(_gen_factory(name, spec))

    factories = "\n\n".join(factory_blocks)
    return f"""\
.pragma library

// =============================================================================
// Auto-generated by qml_model_code_generator v{__version__} — DO NOT EDIT
//
// Model factory functions for all boxpp models.
// Call these to build typed request-body objects.
// Required fields are positional; optional fields go in the trailing opts object.
//
// Import in QML/JS:
//   .import "qrc:/src/js/generated/BoxppModels.js" as M
//
// Example:
//   var body = M.DepositPaymentParams(amount, moneyType, currency, providerId,
//       {{ platform: Qt.platform.os }})
// =============================================================================

{factories}
"""


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------

def main(argv: List[str]) -> int:
    if not (3 <= len(argv) <= 5):
        print(
            "Usage: qml_model_code_generator.py <models_spec_dir> <output_dir>"
            " [<enums_spec_dir>] [<js_output_file>]"
        )
        return 1

    models_dir     = Path(argv[1])
    global _type_registry
    _type_registry = load_registry_or_exit(str(models_dir / "_"))
    output_dir     = Path(argv[2])
    enums_dir      = Path(argv[3]) if len(argv) > 3 else None
    js_output_file = Path(argv[4]) if len(argv) > 4 else None

    if not models_dir.is_dir():
        print(f"ERROR: models_spec_dir not found: {models_dir}")
        return 1

    enum_names = _collect_enum_names(enums_dir)
    output_dir.mkdir(parents=True, exist_ok=True)

    model_names: List[str] = []
    model_specs_by_name: Dict = {}

    for spec_file in sorted(models_dir.rglob("*.yaml")):
        try:
            spec = _load_yaml(spec_file)
        except Exception as exc:
            print(f"WARN: skipping {spec_file.name} — {exc}", file=sys.stderr)
            continue

        if isinstance(spec, dict) and is_derived_model(spec, _type_registry):
            # a derived model: every inherited field plus its own
            spec = flatten_model(spec_file, _type_registry).data

        if spec.get("type") != "object":
            continue

        name = spec.get("name")
        if not name:
            print(f"WARN: skipping {spec_file.name} — missing 'name'", file=sys.stderr)
            continue

        content = generate_qml_model(spec, enum_names)

        out_file = output_dir / f"{name}.qml"
        tmp = out_file.with_suffix(".qml.tmp")
        tmp.write_text(content, encoding="utf-8")
        tmp.replace(out_file)
        model_names.append(str(name))
        model_specs_by_name[str(name)] = spec
        print(f"[qml_model_code_generator] Generated: {out_file}")

    if not model_names:
        print("WARN: no object models found — qmldir not written", file=sys.stderr)
        return 0

    qmldir_content = generate_qmldir(model_names)
    qmldir_file = output_dir / "qmldir"
    qmldir_file.write_text(qmldir_content, encoding="utf-8")
    print(f"[qml_model_code_generator] Generated: {qmldir_file}")
    print(f"[qml_model_code_generator] {len(model_names)} model(s) written to {output_dir}")

    # Optional: also generate BoxppModels.js (JS factory functions for QML consumption)
    if js_output_file:
        js_content = generate_models_js(model_names, model_specs_by_name)
        js_output_file.parent.mkdir(parents=True, exist_ok=True)
        tmp_js = js_output_file.with_suffix(".js.tmp")
        tmp_js.write_text(js_content, encoding="utf-8")
        tmp_js.replace(js_output_file)
        print(f"[qml_model_code_generator] Generated: {js_output_file}  ({len(model_names)} models)")

    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
