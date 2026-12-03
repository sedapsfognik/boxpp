#!/usr/bin/env python3
"""Service headers model generator for boxpp.

Generates C++ validator classes for HTTP headers defined in service specs.
"""

__version__ = "1.0"

import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import yaml

from boxpp_types import TypeRegistry, load_registry_or_exit

# Derived types (spec/types, boxpp's uuid/…): a header of such a type is
# validated against the type's constraints and exposed as its root primitive.
_type_registry: TypeRegistry = TypeRegistry()

_ROOT_TO_HEADER_TYPE = {
    "i8": "i32", "i16": "i32", "i32": "i32", "i64": "i64",
    "u8": "u32", "u16": "u32", "u32": "u32", "u64": "u64",
    "f32": "double", "f64": "double", "bool": "bool", "string": "string",
}


def _cpp_string_literal(s: str) -> str:
    return "R\"boxpp(" + s + ")boxpp\""


def _resolve_header_type(h: Dict) -> Dict:
    """Header with a derived type → its root primitive plus the type's constraints."""
    t = _type_registry.get(h.get("type", ""))
    if t is None:
        return h
    resolved = dict(h)
    resolved["type"] = _ROOT_TO_HEADER_TYPE[t.root]
    resolved["minimum"] = t.minimum
    resolved["maximum"] = t.maximum
    resolved["min_length"] = t.min_length
    resolved["max_length"] = t.max_length
    resolved["pattern"] = t.combined_pattern()
    return resolved


def _validator_args(h: Dict, cpp_type: str) -> str:
    """Constructor arguments after the header name, from a resolved header's constraints."""
    if h["type"] == "string":
        if not (h.get("pattern") or h.get("min_length") is not None or h.get("max_length") is not None):
            return ""
        p = _cpp_string_literal(h["pattern"]) if h.get("pattern") else "std::nullopt"
        mn = f"std::optional<std::size_t>{{{h['min_length']}}}" if h.get("min_length") is not None else "std::nullopt"
        mx = f"std::optional<std::size_t>{{{h['max_length']}}}" if h.get("max_length") is not None else "std::nullopt"
        return f", {p}, {mn}, {mx}"
    if h.get("minimum") is None and h.get("maximum") is None:
        return ""

    def bound(v):
        return "std::nullopt" if v is None else f"std::make_optional(static_cast<{cpp_type}>({v}))"

    return f", {bound(h.get('minimum'))}, {bound(h.get('maximum'))}"


def _load_service_spec(path: Path) -> Dict:
    """Load and parse service specification from YAML file."""
    data = yaml.safe_load(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        raise ValueError("Service specification must be a mapping at the top level")
    return data


def _iter_operations(spec: Dict) -> List[Tuple[str, str, Dict]]:
    """Yield operations from either OpenAPI2 'paths' or boxpp shorthand keys.

    Returns list of (method, path, operation_dict).
    """
    ops: List[Tuple[str, str, Dict]] = []

    # Standard OpenAPI/Swagger 2.0 style: paths: {"/x": {"get": {...}}}
    paths = spec.get("paths", {})
    if isinstance(paths, dict):
        for path, methods in paths.items():
            if not isinstance(methods, dict):
                continue
            for method, op in methods.items():
                if method.lower() not in {"get", "post", "put", "delete", "patch"}:
                    continue
                if not isinstance(op, dict):
                    continue
                ops.append((method.lower(), str(path), op))

    # boxpp shorthand: top-level keys like "http/post/balance".
    for key, value in spec.items():
        if not isinstance(key, str):
            continue
        # "http/<server>/<method>/<path>"
        match = re.match(r"^http/[^/]+/(get|post|put|delete|patch)(/.*)?$", key.strip(), flags=re.IGNORECASE)
        if not match:
            continue
        if not isinstance(value, dict):
            continue
        method = match.group(1).lower()
        path = match.group(2) or "/"
        ops.append((method, path, value))

    return ops


def _load_header_type_from_models(spec_path: Path, header_ref: str) -> Optional[Dict]:
    """Resolve a header reference like 'X-Request-Id' to its YAML model.

    Expected location: <spec_root>/models/http_headers/<HeaderName>.yaml
    where spec_root is the parent of the service spec's directory.
    """
    # BalanceService.yaml lives in .../spec/service; spec_root is .../spec
    spec_root = spec_path.parent.parent
    header_model_path = spec_root / "models" / "http_headers" / f"{header_ref}.yaml"
    if not header_model_path.exists():
        return None
    data = yaml.safe_load(header_model_path.read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        return None
    name = data.get("name") or header_ref
    boxpp_type = data.get("type", "string")
    required = data.get("required", True)
    return {"name": name, "type": boxpp_type, "required": required}


def _collect_header_models(spec: Dict, spec_path: Path) -> Dict[str, List[Dict]]:
    """Extract header definitions per operation from service spec.
    
    Returns dict mapping operation_id -> list of header definitions
    """
    header_models: Dict[str, List[Dict]] = {}

    for _method, _path, op in _iter_operations(spec):
        op_id = op.get("operationId")
        if not op_id:
            continue

        headers: List[Dict] = []
        params = op.get("parameters") or []
        if isinstance(params, list):
            for p in params:
                if not isinstance(p, dict):
                    continue

                # boxpp shorthand supports:
                # 1) - header: X-Request-Id (reference to spec/models/http_headers/X-Request-Id.yaml)
                # 2) - header: {name: X-Request-Id, type: uuid, required: true}
                if "header" not in p:
                    continue

                header_spec = p["header"]
                if isinstance(header_spec, str):
                    resolved = _load_header_type_from_models(spec_path, header_spec)
                    if resolved is None:
                        # Fall back to treating it as a raw header name.
                        resolved = {"name": header_spec, "type": "string", "required": True}
                    header_name = resolved.get("name")
                    header_type = resolved.get("type", "string")
                    required = resolved.get("required", True)
                elif isinstance(header_spec, dict):
                    header_name = header_spec.get("name")
                    header_type = header_spec.get("type", "string")
                    required = header_spec.get("required", True)
                else:
                    continue

                if not header_name:
                    continue

                headers.append({"name": header_name, "type": header_type, "required": required})

        if headers:
            model_name = f"{op_id.replace('handle', '')}Headers"
            header_models[model_name] = headers

    return header_models


def _cpp_field_name(header_name: str) -> str:
    """Convert HTTP header name to C++ field name."""
    # X-Request-Id -> x_request_id
    return header_name.lower().replace("-", "_")


def _cpp_type(boxpp_type: str) -> str:
    """Map boxpp type to C++ type."""
    type_map = {
        "string": "std::string",
        "uuid": "std::string",
        "i32": "int32_t",
        "i64": "int64_t",
        "u32": "uint32_t",
        "u64": "uint64_t",
        "bool": "bool",
        "double": "double",
    }
    return type_map.get(boxpp_type, "std::string")


def _validator_type(boxpp_type: str) -> str:
    """Map boxpp type to validator type."""
    if boxpp_type == "uuid":
        return "UuidFieldValidator"
    elif boxpp_type in ("i32", "i64", "u32", "u64"):
        return "IntegerFieldValidator"
    elif boxpp_type == "bool":
        return "BoolFieldValidator"
    elif boxpp_type == "double":
        return "DoubleFieldValidator"
    else:
        return "StringFieldValidator"


def generate_header_model(model_name: str, headers: List[Dict], service_dir: Path):
    """Generate C++ validator header and implementation for headers model."""
    
    # Generate .hpp file
    hpp_content = f"""// Auto-generated by service_headers_code_generator v{__version__} — DO NOT EDIT
#pragma once

// Generated header validator for {model_name}

#include <boxpp/validators/object/object_validator_base.hpp>
#include <boxpp/validators/field/uuid_field_validator.hpp>
#include <boxpp/validators/field/string_validator.hpp>
#include <boxpp/validators/field/integer_field_validator.hpp>
#include <boxpp/validators/field/bool_field_validator.hpp>
#include <boxpp/validators/field/double_field_validator.hpp>
#include <string>
#include <cstdint>
#include <optional>

class {model_name} : public boxpp::ObjectValidatorBase {{
private:
"""
    
    headers = [_resolve_header_type(h) for h in headers]

    # Add validator members
    for h in headers:
        field_name = _cpp_field_name(h["name"])
        # Normalize header name to lowercase for consistency with PistacheHeaderReader
        header_name_lower = h["name"].lower()
        boxpp_type = h["type"]
        
        if boxpp_type == "uuid":
            hpp_content += f"    boxpp::UuidFieldValidator {field_name}Validator_{{\"{header_name_lower}\"}};\n"
        elif boxpp_type in ("i32", "i64"):
            cpp_type = "int32_t" if boxpp_type == "i32" else "int64_t"
            hpp_content += f"    boxpp::IntegerFieldValidator<{cpp_type}> {field_name}Validator_{{\"{header_name_lower}\"{_validator_args(h, cpp_type)}}};\n"
        elif boxpp_type in ("u32", "u64"):
            cpp_type = "uint32_t" if boxpp_type == "u32" else "uint64_t"
            hpp_content += f"    boxpp::IntegerFieldValidator<{cpp_type}> {field_name}Validator_{{\"{header_name_lower}\"{_validator_args(h, cpp_type)}}};\n"
        elif boxpp_type == "double":
            hpp_content += f"    boxpp::DoubleFieldValidator<double> {field_name}Validator_{{\"{header_name_lower}\"{_validator_args(h, 'double')}}};\n"
        elif boxpp_type == "bool":
            hpp_content += f"    boxpp::BoolFieldValidator {field_name}Validator_{{\"{header_name_lower}\"}};\n"
        else:  # string (including derived string types such as boxpp's uuid)
            hpp_content += f"    boxpp::StringFieldValidator {field_name}Validator_{{\"{header_name_lower}\"{_validator_args(h, 'std::string')}}};\n"
    
    # Add value storage members (using std::optional for the new API)
    for h in headers:
        field_name = _cpp_field_name(h["name"])
        cpp_type = _cpp_type(h["type"])
        hpp_content += f"    std::optional<{cpp_type}> {field_name}_;\n"
    
    hpp_content += f"""public:
    {model_name}() {{
"""
    
    # Register validators
    for h in headers:
        field_name = _cpp_field_name(h["name"])
        hpp_content += f"        registerValidator({field_name}Validator_);\n"
    
    hpp_content += """    }
    
    // Override validate to also extract values
    std::optional<std::string> validate(const boxpp::IDataReader& adapter) const noexcept override {
        auto error = ObjectValidatorBase::validate(adapter);
        if (error) {
            return error;
        }
        
        // Extract values after validation passes
"""
    
    # Extract values from adapter
    for h in headers:
        field_name = _cpp_field_name(h["name"])
        header_name_lower = h["name"].lower()
        boxpp_type = h["type"]
        cpp_type = _cpp_type(h["type"])
        
        if boxpp_type in ("i32", "i64", "u32", "u64"):
            if boxpp_type == "i32":
                getter = "getInt32Field"
            elif boxpp_type == "i64":
                getter = "getInt64Field"
            elif boxpp_type == "u32":
                getter = "getUInt32Field"
            else:  # u64
                getter = "getUInt64Field"
            hpp_content += f"        (void)adapter.{getter}(\"{header_name_lower}\", const_cast<{model_name}*>(this)->{field_name}_);\n"
        elif boxpp_type == "bool":
            hpp_content += f"        (void)adapter.getBoolField(\"{header_name_lower}\", const_cast<{model_name}*>(this)->{field_name}_);\n"
        elif boxpp_type == "double":
            hpp_content += f"        (void)adapter.getF64Field(\"{header_name_lower}\", const_cast<{model_name}*>(this)->{field_name}_);\n"
        else:  # string or uuid
            hpp_content += f"        (void)adapter.getStringField(\"{header_name_lower}\", const_cast<{model_name}*>(this)->{field_name}_);\n"
    
    hpp_content += """        return std::nullopt;
    }
    
    // Getters for header values
"""
    
    # Add getters (return optional reference)
    for h in headers:
        field_name = _cpp_field_name(h["name"])
        cpp_type = _cpp_type(h["type"])
        hpp_content += f"    const std::optional<{cpp_type}>& {field_name}() const noexcept {{ return {field_name}_; }}\n"
    
    hpp_content += """};
"""
    
    # Generate .cpp file (empty for header-only)
    cpp_content = "// Intentionally left empty; all validator logic is header-only.\n"
    
    # Write files
    headers_dir = service_dir / "generated" / "cpp" / "service" / "http_headers"
    headers_dir.mkdir(parents=True, exist_ok=True)
    
    hpp_path = headers_dir / f"{model_name}.hpp"
    cpp_path = headers_dir / f"{model_name}.cpp"
    
    hpp_path.write_text(hpp_content, encoding="utf-8")
    cpp_path.write_text(cpp_content, encoding="utf-8")
    
    print(f"Generated {hpp_path}")
    print(f"Generated {cpp_path}")


def main(argv: List[str]) -> int:
    if len(argv) not in {3, 4}:
        print("Usage: service_headers_code_generator.py <spec.yaml> <service_dir> [stamp_file]")
        return 1

    spec_path = Path(argv[1])
    service_dir = Path(argv[2])
    stamp_file = Path(argv[3]) if len(argv) == 4 else None

    global _type_registry
    _type_registry = load_registry_or_exit(str(spec_path))
    spec = _load_service_spec(spec_path)
    header_models = _collect_header_models(spec, spec_path)
    
    if not header_models:
        print("No header models to generate")
        return 0
    
    for model_name, headers in header_models.items():
        generate_header_model(model_name, headers, service_dir)

    if stamp_file is not None:
        stamp_file.parent.mkdir(parents=True, exist_ok=True)
        stamp_file.touch()

    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
