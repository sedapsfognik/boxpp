"""QML models: one `<Model>.qml` (a QtObject) per object model, a `qmldir`, and
`BoxppModels.js` (factory functions), for Qt/QML front ends.

    boxpp qml-models <models dir> -o <dir> [--enums <enums dir>] [--js <BoxppModels.js>]

Each QtObject has a typed property per field (optional<X> is a `var`, an enum an
`int`) and toBody(), which returns a plain JS object without the optionals left
`undefined`.
"""


import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

from boxpp_codegen.common.errors import SpecError
from boxpp_codegen.common import layout
from boxpp_codegen.common.output import banner, write_file
from boxpp_codegen.spec.types import TypeRegistry, load_registry_or_exit
from boxpp_codegen.spec.models import flatten_model, is_derived_model, load_spec

# Derived types travel as their root primitive; loaded in run().
_type_registry: TypeRegistry = TypeRegistry()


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
def _is_optional(spec_type: str) -> bool:
    return bool(re.match(r"^optional<.+>$", spec_type.strip()))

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


def _collect_enum_names(enums_dir: Optional[Path]) -> Set[str]:
    if not enums_dir or not enums_dir.is_dir():
        return set()
    names: Set[str] = set()
    for f in enums_dir.rglob("*.yaml"):
        try:
            spec = load_spec(f)
            n = spec.get("name")
            if n:
                names.add(str(n))
        except Exception:
            pass
    return names


# ---------------------------------------------------------------------------
# Code generation
# ---------------------------------------------------------------------------

def generate_qml_model(spec: Dict, enum_names: Set[str], source: str) -> str:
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
        f"{banner('qml-models', source)}\n"
        f"import QtQml 2.15\n"
        f"\n"
        f"//\n"
        f"// {description}\n"
        f"//\n"
        f"// Usage:\n"
        f"//   import \"qrc:/src/qml/generated\"\n"
        f"//   {name} {{ id: params; ... }}\n"
        f"//   params.toBody()   // a plain JS object: the request body\n"
        f"\n"
        f"QtObject {{\n"
        f"{props_block}"
        f"{separator}"
        f"{to_body_block}\n"
        f"}}\n"
    )


def generate_qmldir(model_names: List[str]) -> str:
    lines = [
        banner("qml-models", "models/*.yaml", comment="#"),
        f"module {layout.qml_name('Models')}",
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

{banner("qml-models", "models/*.yaml")}
// =============================================================================
// Model factory functions for all boxpp models.
// Call these to build typed request-body objects.
// Required fields are positional; optional fields go in the trailing opts object.
//
// Import in QML/JS:
//   .import "qrc:/src/js/generated/{layout.qml_name("Models")}.js" as M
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

def run(models_dir: Path, output_dir: Path, enums_dir: Optional[Path] = None,
        js_output_file: Optional[Path] = None) -> None:
    """<Model>.qml and qmldir for every object model under models_dir; BoxppModels.js if js_output_file."""
    global _type_registry
    models_dir, output_dir = Path(models_dir), Path(output_dir)
    enums_dir = Path(enums_dir) if enums_dir else None
    js_output_file = Path(js_output_file) if js_output_file else None
    if not models_dir.is_dir():
        raise SpecError(f"models spec folder not found: {models_dir}")
    _type_registry = load_registry_or_exit(str(models_dir / "_"))
    enum_names = _collect_enum_names(enums_dir)
    output_dir.mkdir(parents=True, exist_ok=True)

    model_names: List[str] = []
    model_specs_by_name: Dict = {}

    for spec_file in sorted(models_dir.rglob("*.yaml")):
        try:
            spec = load_spec(spec_file)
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

        content = generate_qml_model(spec, enum_names, spec_file.name)

        out_file = output_dir / f"{name}.qml"
        write_file(out_file, content)
        model_names.append(str(name))
        model_specs_by_name[str(name)] = spec
        print(f"Generated: {out_file}")

    if not model_names:
        print("WARN: no object models found — qmldir not written", file=sys.stderr)
        return

    qmldir_content = generate_qmldir(model_names)
    qmldir_file = output_dir / "qmldir"
    write_file(qmldir_file, qmldir_content)
    print(f"Generated: {qmldir_file}")
    print(f"{len(model_names)} model(s) written to {output_dir}")

    # Optional: also generate BoxppModels.js (JS factory functions for QML consumption)
    if js_output_file:
        js_content = generate_models_js(model_names, model_specs_by_name)
        write_file(js_output_file, js_content)
        print(f"Generated: {js_output_file}  ({len(model_names)} models)")
