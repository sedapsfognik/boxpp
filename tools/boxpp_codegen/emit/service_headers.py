"""HTTP header validators: one `<Endpoint>Headers` model per endpoint with `header:`
parameters, written to <protocol>/generated/cpp/service/http_headers/.

    boxpp service-headers <spec.yaml> -o <protocol dir>
    boxpp service-headers <spec.yaml> --list     the model names, `;`-separated (for CMake)
"""


import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from boxpp_codegen.common.errors import SpecError
from boxpp_codegen.common.output import banner, write_file
from boxpp_codegen.spec.types import TypeRegistry, load_registry_or_exit
from boxpp_codegen.spec.models import load_spec
from boxpp_codegen.spec.service import http_operations, load_service_spec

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
    resolved["excluded"] = list(t.excluded)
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
        mn = f"std::optional<std::uint64_t>{{{h['min_length']}}}" if h.get("min_length") is not None else "std::nullopt"
        mx = f"std::optional<std::uint64_t>{{{h['max_length']}}}" if h.get("max_length") is not None else "std::nullopt"
        return f", {p}, {mn}, {mx}"
    excluded = h.get("excluded") or []
    if h.get("minimum") is None and h.get("maximum") is None and not excluded:
        return ""

    def bound(v):
        return "std::nullopt" if v is None else f"std::make_optional(static_cast<{cpp_type}>({v}))"

    args = f", {bound(h.get('minimum'))}, {bound(h.get('maximum'))}"
    if excluded:
        args += f", false, false, std::vector<{cpp_type}>{{{', '.join(f'static_cast<{cpp_type}>({v})' for v in excluded)}}}"
    return args


class HeaderSpecError(SpecError):
    """An HTTP header model (models/http_headers/<name>.yaml) that breaks the dialect."""


def _load_header_type_from_models(spec_path: Path, header_ref: str) -> Optional[Dict]:
    """The model of the header `header_ref` (lowercase, as the service spec names it):
    <spec root>/models/http_headers/<header-name>.yaml, e.g. x-request-id.yaml with
    `name: x-request-id` and `type: uuid`. None when it has none (a plain string).

    A header's name is lowercase everywhere, so a model file or `name:` with an uppercase letter is
    refused with the lowercase form."""
    # BalanceService.yaml lives in .../spec/service; spec_root is .../spec
    headers_dir = spec_path.parent.parent / "models" / "http_headers"
    for other in sorted(headers_dir.glob("*.yaml")) if headers_dir.is_dir() else []:
        if other.stem != other.stem.lower():
            raise HeaderSpecError(f"{other}: header names are lowercase — rename it to "
                                  f"models/http_headers/{other.stem.lower()}.yaml (`name: {other.stem.lower()}`)")
    header_model_path = headers_dir / f"{header_ref}.yaml"
    if not header_model_path.exists():
        return None
    data = load_spec(header_model_path)
    if not isinstance(data, dict):
        return None
    name = data.get("name") or header_ref
    if name != header_ref:
        raise HeaderSpecError(f"{header_model_path}: `name: {name}` — a header model is named as its file, "
                              f"lowercase: `name: {header_ref}`")
    boxpp_type = data.get("type", "string")
    required = data.get("required", True)
    return {"name": name, "type": boxpp_type, "required": required}


def _collect_header_models(spec: Dict, spec_path: Path) -> Dict[str, List[Dict]]:
    """Header model name -> its header definitions, for every HTTP endpoint with headers.

    The endpoints and their header model names come from the service generator
    (`_collect_operations`), so both agree on every endpoint, including one whose
    operationId is left to its default.
    """
    header_models: Dict[str, List[Dict]] = {}

    for operation in http_operations(spec):
        model_name = operation.get("headersModel")
        if not model_name:
            continue

        headers: List[Dict] = []
        # `headers: [x-request-id, optional<x-trace-id>]`: each header's type is its spec in
        # spec/models/http_headers/<header-name>.yaml (a plain string without one); `optional<…>`
        # makes it optional whatever that spec says.
        for header in operation.get("headers") or []:
            resolved = _load_header_type_from_models(spec_path, header["name"]) or {
                "name": header["name"], "type": "string", "required": True}
            headers.append({
                "name": resolved.get("name") or header["name"],
                "type": resolved.get("type", "string"),
                "required": header["required"] and resolved.get("required", True),
            })

        if headers:
            header_models[model_name] = headers

    return header_models


def _cpp_field_name(header_name: str) -> str:
    """The C++ name of a header's getter: x-request-id → xRequestId (camelCase, like every model field)."""
    parts = header_name.lower().split("-")
    return parts[0] + "".join(part.capitalize() for part in parts[1:])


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

_READERS = {"i32": "getInt32Field", "i64": "getInt64Field", "u32": "getUInt32Field", "u64": "getUInt64Field",
            "bool": "getBoolField", "double": "getF64Field"}


def _validator_member(h: Dict) -> str:
    """The field validator of one (resolved) header, as a member."""
    field_name = _cpp_field_name(h["name"])
    # The header's name, lowercase like every header name (PistacheHeaderReader reads it so)
    header_name = h["name"]
    boxpp_type = h["type"]
    if boxpp_type == "uuid":
        return f"    boxpp::UuidFieldValidator {field_name}Validator_{{\"{header_name}\"}};\n"
    if boxpp_type in ("i32", "i64", "u32", "u64"):
        cpp_type = {"i32": "int32_t", "i64": "int64_t", "u32": "uint32_t", "u64": "uint64_t"}[boxpp_type]
        return (f"    boxpp::IntegerFieldValidator<{cpp_type}> {field_name}Validator_"
                f"{{\"{header_name}\"{_validator_args(h, cpp_type)}}};\n")
    if boxpp_type == "double":
        return f"    boxpp::DoubleFieldValidator<double> {field_name}Validator_{{\"{header_name}\"{_validator_args(h, 'double')}}};\n"
    if boxpp_type == "bool":
        return f"    boxpp::BoolFieldValidator {field_name}Validator_{{\"{header_name}\"}};\n"
    # string (including derived string types such as boxpp's uuid)
    return f"    boxpp::StringFieldValidator {field_name}Validator_{{\"{header_name}\"{_validator_args(h, 'std::string')}}};\n"


def generate_header_model(model_name: str, headers: List[Dict], service_dir: Path, source: str):
    """<Model>.hpp (the headers' validator, declared) and <Model>.cpp (its members)."""
    headers = [_resolve_header_type(h) for h in headers]

    hpp = [f"""{banner("service-headers", source)}
#pragma once

#include <boxpp/validators/ObjectValidatorBase.hpp>
#include <boxpp/validators/field/UuidFieldValidator.hpp>
#include <boxpp/validators/field/StringFieldValidator.hpp>
#include <boxpp/validators/field/IntegerFieldValidator.hpp>
#include <boxpp/validators/field/BoolFieldValidator.hpp>
#include <boxpp/validators/field/DoubleFieldValidator.hpp>
#include <string>
#include <cstdint>
#include <optional>

/// The HTTP headers of one endpoint: validate() checks them and keeps their values, which the
/// getters return.
class {model_name} : public boxpp::ObjectValidatorBase {{
public:
    {model_name}() noexcept;

    /// Checks every header, then keeps their values.
    std::optional<std::string> validate(const boxpp::DataReader& adapter) const noexcept override;

"""]
    for h in headers:
        field_name = _cpp_field_name(h["name"])
        hpp.append(f"    const std::optional<{_cpp_type(h['type'])}>& {field_name}() const noexcept;\n")
    hpp.append("\nprivate:\n")
    for h in headers:
        hpp.append(_validator_member(h))
    for h in headers:
        field_name = _cpp_field_name(h["name"])
        hpp.append(f"    mutable std::optional<{_cpp_type(h['type'])}> {field_name}_;  // filled by validate()\n")
    hpp.append("};\n")

    cpp = [f"""{banner("service-headers", source)}
#include "{model_name}.hpp"

{model_name}::{model_name}() noexcept
{{
"""]
    for h in headers:
        cpp.append(f"    registerValidator({_cpp_field_name(h['name'])}Validator_);\n")
    cpp.append(f"""}}

std::optional<std::string> {model_name}::validate(const boxpp::DataReader& adapter) const noexcept
{{
    const std::optional<std::string> error = ObjectValidatorBase::validate(adapter);
    if (error) {{
        return error;
    }}
    // Valid: keep the values
""")
    for h in headers:
        field_name = _cpp_field_name(h["name"])
        reader = _READERS.get(h["type"], "getStringField")
        cpp.append(f"    (void)adapter.{reader}(\"{h['name']}\", {field_name}_);\n")
    cpp.append("    return std::nullopt;\n}\n")
    for h in headers:
        field_name = _cpp_field_name(h["name"])
        cpp.append(f"\nconst std::optional<{_cpp_type(h['type'])}>& {model_name}::{field_name}() const noexcept\n"
                   f"{{\n    return {field_name}_;\n}}\n")

    headers_dir = service_dir / "generated" / "cpp" / "service" / "http_headers"
    for path, content in ((headers_dir / f"{model_name}.hpp", "".join(hpp)),
                          (headers_dir / f"{model_name}.cpp", "".join(cpp))):
        write_file(path, content)
        print(f"Generated {path}")


def list_models(spec_path: Path) -> List[str]:
    """The header model names of a service spec (what run() writes)."""
    spec_path = Path(spec_path)
    return list(_collect_header_models(load_service_spec(spec_path), spec_path))


def run(spec_path: Path, protocol_dir: Path) -> None:
    global _type_registry
    spec_path = Path(spec_path)
    _type_registry = load_registry_or_exit(str(spec_path))
    header_models = _collect_header_models(load_service_spec(spec_path), spec_path)
    if not header_models:
        print("No header models to generate")
    for model_name, headers in header_models.items():
        generate_header_model(model_name, headers, Path(protocol_dir), spec_path.name)
