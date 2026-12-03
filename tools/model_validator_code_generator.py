#!/usr/bin/env python3

"""boxpp model/validator C++ code generator (Python).

This script replaces the legacy C++ ValidatorCodeGenerator. It reads a
YAML schema file (using the same subset of YAML that SchemaParser.cpp
supports) and emits:

    - <TypeName>Validator.hpp
    - <TypeName>Validator.cpp (currently empty, kept for compatibility)
    - <TypeName>.hpp (validated model wrapper)

Usage:
    model_validator_code_generator.py <schema.yaml> <output_dir>

It mirrors the behaviour of boxpp_codegen so existing CMake custom
commands that generated validators/models per YAML spec can be
retargeted to this script.
"""

from __future__ import annotations

__version__ = "1.0"

import os
import sys
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple

# C++ namespace for generated enums and clients: the project's own namespace,
# set with --namespace=<ns>. boxpp's own specs use the default.
_GENERATED_NS = "boxpp"


def _pop_namespace_arg(argv: List[str]) -> List[str]:
    """Strip `--namespace=<ns>` / `--namespace <ns>` from argv into _GENERATED_NS."""
    global _GENERATED_NS
    rest: List[str] = []
    i = 0
    while i < len(argv):
        arg = argv[i]
        if arg.startswith("--namespace="):
            _GENERATED_NS = arg.split("=", 1)[1]
        elif arg == "--namespace" and i + 1 < len(argv):
            _GENERATED_NS = argv[i + 1]
            i += 1
        else:
            rest.append(arg)
        i += 1
    return rest


def _library_from_int_hook(name: str) -> str:
    """Specialise boxpp::fromInt for an enum generated outside namespace boxpp.

    boxpp::IntegerEnumFieldValidator<E> validates through boxpp::fromInt<E>;
    the enum's own fromInt lives in the project namespace, so forward to it.
    """
    ns = _GENERATED_NS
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

from external_type_code_generator import ExternalTypeInfo
from boxpp_types import TypeRegistry, TypeSpecError, load_registry_or_exit, resolve_field_constraints
from boxpp_models import flatten_model, is_derived_model, render_yaml

# Registry of derived types (spec/types, boxpp's uuid/base64/timestamp/ms,
# legacy `type: external` specs), loaded in main() for the spec being generated.
_type_registry: TypeRegistry = TypeRegistry()

# Set while generating a derived model (spec `type: <ParentModel>`): the parent's
# name and its resolved definition, for the explicit upcast toParent(model).
_derivation_parent: Optional[str] = None
_derivation_parent_def: Optional["SwaggerObjectDef"] = None


# ----------------------------- Data model -----------------------------

@dataclass
class FieldConstraint:
    field_name: str
    type: str = "string"
    format: str = ""
    is_required: bool = True  # All fields required by default
    is_nullable: bool = False
    is_custom_type: bool = False
    is_array: bool = False
    is_nested_object: bool = False  # True if this is a nested object with ref type
    nested_object_type: str = ""    # The nested object type name (preserved after resolve)
    is_external_type: bool = False  # True if this is an external type (e.g. ms, timestamp)
    external_type_info: Optional["ExternalTypeInfo"] = None  # Populated for external types
    strong_type: str = ""  # C++ strong type (generated or boxpp-provided) when the field's type is one
    derived_type: str = ""  # spec/types name the field was declared with (e.g. NoteId)
    element_type: str = ""
    pattern: str = ""
    min_value: Optional[int] = None
    max_value: Optional[int] = None
    min_length: Optional[int] = None
    max_length: Optional[int] = None
    expected_bool: Optional[bool] = None
    const_value: Optional[str] = None  # `const: …` (raw spec text) — a constant of the model, not a member
    enum_values: List[str] = field(default_factory=list)
    enum_ref: str = ""  # Reference to enum type name
    ref_type: str = ""  # Reference to object/model type name
    example: str = ""
    description: str = ""


@dataclass
class TypeDefinition:
    type_name: str
    description: str = ""
    fields: List[FieldConstraint] = field(default_factory=list)
    required: List[str] = field(default_factory=list)


@dataclass
class SwaggerObjectDef:
    object_name: str
    description: str = ""
    type_definitions: List[TypeDefinition] = field(default_factory=list)
    fields: List[FieldConstraint] = field(default_factory=list)
    consts: List[FieldConstraint] = field(default_factory=list)  # `const:` fields, kept out of `fields`


def _split_consts(defn: "SwaggerObjectDef") -> None:
    """Move the `const: N` fields out of the members: the model has them as constants."""
    defn.consts = [f for f in defn.fields if f.const_value is not None]
    defn.fields = [f for f in defn.fields if f.const_value is None]


def _const_is_string(f: FieldConstraint) -> bool:
    return _get_primitive_type_name(f.type) == "std::string"


def _const_cpp_type(f: FieldConstraint) -> str:
    return "std::string_view" if _const_is_string(f) else _get_primitive_type_name(f.type)


def _const_literal(f: FieldConstraint) -> str:
    """The const as a C++ literal: "echo" or 7."""
    return f'"{_escape_string(f.const_value)}"' if _const_is_string(f) else str(int(f.const_value))


def _const_name(f: FieldConstraint) -> str:
    """kTypeId for type_id."""
    return "k" + "".join(part[:1].upper() + part[1:] for part in f.field_name.split("_") if part)


# --------------------------- YAML utilities --------------------------


def _trim(s: str) -> str:
    return s.strip(" \t\r\n")


def _indent(line: str) -> int:
    i = 0
    while i < len(line) and line[i] == " ":
        i += 1
    return i


def _split_lines(text: str) -> List[str]:
    return text.splitlines()


def _extract_yaml_value(line: str) -> str:
    colon = line.find(":")
    if colon == -1:
        return ""
    return _trim(line[colon + 1 :])


# ------------------------ YAML schema parsing ------------------------


def _is_custom_type(type_name: str) -> bool:
    if not type_name:
        return False
    primitives = {
        "i8",
        "i16",
        "i32",
        "i64",
        "u8",
        "u16",
        "u32",
        "u64",
        "string",
        "bool",
        "boolean",
        "integer",
        "number",
        "enum",
        "json",
        "object",
        "f32",
        "f64",
    }
    if type_name in primitives:
        return False
    return type_name[0].isupper()


def _parse_yaml_property(field_name: str, prop_lines: List[str]) -> FieldConstraint:
    c = FieldConstraint(field_name=field_name)
    c.type = "string"

    in_enum_values = False

    for raw in prop_lines:
        line = _trim(raw)
        if not line or line.startswith("#"):
            continue

        if "enum:" in line:
            in_enum_values = True
            # Support inline ["a", "b"] syntax
            b_start = line.find("[")
            b_end = line.find("]")
            if b_start != -1 and b_end != -1 and b_end > b_start:
                inner = line[b_start + 1 : b_end]
                for val in inner.split(","):
                    val = _trim(val)
                    if val.startswith("\"") and val.endswith("\"") and len(val) >= 2:
                        val = val[1:-1]
                    if val:
                        c.enum_values.append(val)
                in_enum_values = False
            continue

        if in_enum_values and line.startswith("-"):
            enum_val = _trim(line[1:])
            if enum_val.startswith("\"") and enum_val.endswith("\"") and len(enum_val) >= 2:
                enum_val = enum_val[1:-1]
            if enum_val:
                c.enum_values.append(enum_val)
            continue

        if in_enum_values and ":" in line and not line.startswith("-"):
            in_enum_values = False

        colon = line.find(":")
        if colon == -1:
            continue
        key = _trim(line[:colon])
        value = _trim(line[colon + 1 :])

        if key == "type":
            # Handle optional<type> syntax - marks field as not required
            if value.startswith("optional<") and value.endswith(">"):
                c.is_required = False
                # Find matching closing bracket for optional<
                depth = 1
                start_idx = 9  # len("optional<")
                for i in range(start_idx, len(value)):
                    if value[i] == '<':
                        depth += 1
                    elif value[i] == '>':
                        depth -= 1
                        if depth == 0:
                            value = value[start_idx:i]
                            break

            # Reject bare 'array' without element type — use array<T> notation
            if value == "array":
                print(f"ERROR: field '{field_name}' uses bare 'type: array'. "
                      f"Use array<T> notation instead (e.g. array<i64>, array<MyModel>).", file=sys.stderr)
                sys.exit(1)

            # Reject inline nested objects — use a separate model YAML
            if value == "object":
                print(f"ERROR: field '{field_name}' uses 'type: object'. "
                      f"Inline nested objects are not supported. "
                      f"Extract the object into its own YAML model file and reference it by name.", file=sys.stderr)
                sys.exit(1)
            
            if value.startswith("array<") and value.endswith(">"):
                c.is_array = True
                # Find matching closing bracket for array<
                depth = 1
                start_idx = 6  # len("array<")
                for i in range(start_idx, len(value)):
                    if value[i] == '<':
                        depth += 1
                    elif value[i] == '>':
                        depth -= 1
                        if depth == 0:
                            c.element_type = _trim(value[start_idx:i])
                            break
                c.type = c.element_type
                c.is_custom_type = _is_custom_type(c.element_type)
            else:
                c.type = value
                c.is_custom_type = _is_custom_type(value)
        elif key == "description":
            c.description = value
        elif key == "example":
            c.example = value
        elif key == "format":
            c.format = value
            if c.type == "string" and value == "json":
                c.type = "json"
                c.is_custom_type = _is_custom_type(c.type)
        elif key == "pattern":
            if len(value) >= 2 and value[0] == value[-1] and value[0] in "\"'":
                value = value[1:-1]
            c.pattern = value
        elif key == "ref":
            if c.type in {"integer_enum", "string_enum"}:
                c.enum_ref = value
            else:
                c.ref_type = value
        elif key == "minimum":
            try:
                c.min_value = int(value)
            except Exception:
                try:
                    c.min_value = float(value)
                except Exception:
                    pass
        elif key == "maximum":
            try:
                c.max_value = int(value)
            except Exception:
                try:
                    c.max_value = float(value)
                except Exception:
                    pass
        elif key == "minLength":
            try:
                c.min_length = int(value)
            except Exception:
                pass
        elif key == "maxLength":
            try:
                c.max_length = int(value)
            except Exception:
                pass
        elif key == "const":
            if len(value) >= 2 and value[0] == value[-1] and value[0] in "\"'":
                value = value[1:-1]
            c.const_value = value
        elif key == "default":
            if value == "true":
                c.expected_bool = True
            elif value == "false":
                c.expected_bool = False
        elif key in {"nullable", "isNullable"}:
            v = value.lower()
            if v in {"true", "yes", "1"}:
                c.is_nullable = True
            elif v in {"false", "no", "0"}:
                c.is_nullable = False

    return c


def _parse_yaml_schema(text: str) -> SwaggerObjectDef:
    lines = _split_lines(text)
    result = SwaggerObjectDef(object_name="")

    # First pass: read name/description/types
    i = 0
    while i < len(lines):
        line = lines[i]
        t = _trim(line)
        if not t or t.startswith("#"):
            i += 1
            continue

        # Only process top-level keys (indent 0) for name/description
        if _indent(line) == 0 and t.startswith("name:"):
            result.object_name = _extract_yaml_value(line) or "GeneratedValidator"
        elif _indent(line) == 0 and t.startswith("description:"):
            result.description = _extract_yaml_value(line)
        elif t.startswith("types:"):
            base_indent = _indent(line)
            j = i + 1
            while j < len(lines):
                type_line = lines[j]
                if not type_line or type_line.strip() == "":
                    j += 1
                    continue
                indent = _indent(type_line)
                if indent <= base_indent:
                    break

                type_trim = _trim(type_line)
                if not type_trim or type_trim.startswith("#"):
                    j += 1
                    continue
                if ":" not in type_trim:
                    j += 1
                    continue

                colon_pos = type_trim.find(":")
                type_name = _trim(type_trim[:colon_pos])
                if type_name in {"properties", "required"}:
                    j += 1
                    continue

                type_def = TypeDefinition(type_name=type_name)

                k = j + 1
                while k < len(lines):
                    prop_line = lines[k]
                    if not prop_line or prop_line.strip() == "":
                        k += 1
                        continue
                    prop_indent = _indent(prop_line)
                    if prop_indent <= indent:
                        break

                    prop_trim = _trim(prop_line)
                    if not prop_trim or prop_trim.startswith("#"):
                        k += 1
                        continue

                    if prop_trim.startswith("properties:"):
                        m = k + 1
                        while m < len(lines):
                            field_line = lines[m]
                            if not field_line or field_line.strip() == "":
                                m += 1
                                continue
                            field_indent = _indent(field_line)
                            if field_indent <= prop_indent:
                                break
                            field_trim = _trim(field_line)
                            if not field_trim or field_trim.startswith("#"):
                                m += 1
                                continue
                            if ":" not in field_trim:
                                m += 1
                                continue
                            field_colon = field_trim.find(":")
                            field_name = _trim(field_trim[:field_colon])
                            if field_name in {
                                "type",
                                "description",
                                "example",
                                "pattern",
                                "minimum",
                                "maximum",
                                "minLength",
                                "maxLength",
                                "default",
                                "enum",
                            }:
                                m += 1
                                continue

                            # Collect property sub-lines
                            field_lines: List[str] = []
                            n = m + 1
                            while n < len(lines):
                                c_line = lines[n]
                                c_indent = _indent(c_line)
                                if c_indent <= field_indent:
                                    break
                                field_lines.append(c_line)
                                n += 1

                            constraint = _parse_yaml_property(field_name, field_lines)
                            type_def.fields.append(constraint)
                            m = n
                        k = m
                        continue
                    elif prop_trim.startswith("required:"):
                        # Legacy: skip required section, all fields required by default
                        # Use optional<type> to mark optional fields
                        m = k + 1
                        while m < len(lines):
                            req_line = lines[m]
                            if not req_line or req_line.strip() == "":
                                m += 1
                                continue
                            req_indent = _indent(req_line)
                            if req_indent <= prop_indent:
                                break
                            m += 1
                        k = m
                        continue

                    k += 1

                if type_def.type_name and type_def.fields:
                    result.type_definitions.append(type_def)
                j = k

            i = j
            continue

        i += 1

    # Fallback for simple schemas with top-level properties/required
    if not result.type_definitions:
        type_def = TypeDefinition(type_name=result.object_name or "GeneratedType")
        root_indent = 0
        i = 0
        while i < len(lines):
            line = lines[i]
            t = _trim(line)
            if not t or t.startswith("#"):
                i += 1
                continue
            indent = _indent(line)
            if indent != root_indent:
                i += 1
                continue

            if t.startswith("properties:"):
                prop_indent = indent
                j = i + 1
                while j < len(lines):
                    field_line = lines[j]
                    if not field_line or field_line.strip() == "":
                        j += 1
                        continue
                    field_indent = _indent(field_line)
                    if field_indent <= prop_indent:
                        break
                    field_trim = _trim(field_line)
                    if not field_trim or field_trim.startswith("#"):
                        j += 1
                        continue
                    if ":" not in field_trim:
                        j += 1
                        continue
                    field_colon = field_trim.find(":")
                    field_name = _trim(field_trim[:field_colon])
                    if field_name in {
                        "type",
                        "description",
                        "example",
                        "pattern",
                        "minimum",
                        "maximum",
                        "minLength",
                        "maxLength",
                        "default",
                        "enum",
                    }:
                        j += 1
                        continue
                    field_lines: List[str] = []
                    n = j + 1
                    while n < len(lines):
                        c_line = lines[n]
                        c_indent = _indent(c_line)
                        if c_indent <= field_indent:
                            break
                        field_lines.append(c_line)
                        n += 1
                    constraint = _parse_yaml_property(field_name, field_lines)
                    type_def.fields.append(constraint)
                    j = n
                i = j
                continue
            elif t.startswith("required:"):
                # Legacy: skip required section, all fields required by default
                # Use optional<type> to mark optional fields
                req_indent = indent
                j = i + 1
                while j < len(lines):
                    req_line = lines[j]
                    if not req_line or req_line.strip() == "":
                        j += 1
                        continue
                    this_indent = _indent(req_line)
                    if this_indent <= req_indent:
                        break
                    j += 1
                i = j
                continue

            i += 1

        if type_def.type_name:
            result.type_definitions.append(type_def)

    return result


def _enum_kind_from_spec(enum_name: str, schema_path: str) -> Optional[str]:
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
            import yaml as _yaml
            with open(enum_path, "r", encoding="utf-8") as ef:
                data = _yaml.safe_load(ef)
            spec_type = data.get("type", "") if isinstance(data, dict) else ""
        except Exception:
            continue
        if spec_type in ("integer_enum", "string_enum"):
            return spec_type
    return None


def _resolve_field_refs(field: FieldConstraint, schema_path: str) -> None:
    if field.type == "object" and field.ref_type:
        # Mark as nested object and preserve the type before we transform
        field.is_nested_object = True
        field.nested_object_type = field.ref_type
        field.type = field.ref_type
        field.ref_type = ""
        field.is_custom_type = True

    # Derived types (spec/types, boxpp's types, legacy externals) — before
    # enum/nested-object logic. The field travels as the type's root primitive,
    # is validated against the type's constraints narrowed by the field's own,
    # and is held in C++ as the type's representation (a strong type, or e.g.
    # std::chrono::milliseconds).
    type_to_check = field.element_type if (field.is_array and field.element_type) else field.type
    if type_to_check in _type_registry:
        t = _type_registry.get(type_to_check)
        cpp = _type_registry.field_cpp(type_to_check, _GENERATED_NS)
        field.derived_type = type_to_check
        field.strong_type = cpp["strong"]
        field.is_external_type = True
        field.external_type_info = ExternalTypeInfo(
            name=type_to_check, transport_type=t.root, gen_type=cpp["gen_type"],
            wrap=cpp["wrap"], unwrap=cpp["unwrap"], include=cpp["include"], description=t.description)
        field.is_custom_type = False
        if field.is_array:
            # Array-level minLength/maxLength stay the array's; each element is
            # checked by its own type (see createFromMemory).
            field.element_type = t.root
            field.type = t.root
            return
        own = {
            "minimum": field.min_value,
            "maximum": field.max_value,
            "minLength": field.min_length,
            "maxLength": field.max_length,
            "pattern": field.pattern or None,
        }
        try:
            merged = resolve_field_constraints(_type_registry, type_to_check, own,
                                               f"{schema_path}: field '{field.field_name}'")
        except TypeSpecError as exc:
            print(f"ERROR: {exc}", file=sys.stderr)
            sys.exit(1)
        field.min_value = merged.minimum
        field.max_value = merged.maximum
        field.min_length = merged.min_length
        field.max_length = merged.max_length
        field.pattern = merged.combined_pattern() or ""
        field.type = t.root
        return

    if field.is_custom_type and not field.is_array:
        enum_kind = _enum_kind_from_spec(field.type, schema_path)
        if enum_kind:
            field.enum_ref = field.type
            field.type = enum_kind
            field.is_custom_type = False
        else:
            # Custom type that's not an enum is a nested object reference
            field.is_nested_object = True
            field.nested_object_type = field.type


# --------------------------- Code generation -------------------------


def _escape_string(s: str) -> str:
    out = []
    for c in s:
        if c == '"':
            out.append("\\\"")
        elif c == "\\":
            out.append("\\\\")
        elif c == "\n":
            out.append("\\n")
        elif c == "\r":
            out.append("\\r")
        elif c == "\t":
            out.append("\\t")
        else:
            out.append(c)
    return "".join(out)


def _determine_integer_type(min_val: int, max_val: int) -> str:
    import math

    if min_val >= -128 and max_val <= 127:
        return "int8_t"
    if min_val >= -32768 and max_val <= 32767:
        return "int16_t"
    return "int32_t"


def _determine_integer_type_from_name(type_name: str, min_val: int, max_val: int) -> str:
    mapping = {
        "i8": "int8_t",
        "i16": "int16_t",
        "i32": "int32_t",
        "i64": "int64_t",
        "u8": "uint8_t",
        "u16": "uint16_t",
        "u32": "uint32_t",
        "u64": "uint64_t",
    }
    if type_name in mapping:
        return mapping[type_name]
    return _determine_integer_type(min_val, max_val)


def _get_primitive_type_name(type_name: str) -> str:
    if type_name == "i8":
        return "int8_t"
    if type_name == "i16":
        return "int16_t"
    if type_name == "i32":
        return "int32_t"
    if type_name == "i64":
        return "int64_t"
    if type_name == "u8":
        return "uint8_t"
    if type_name == "u16":
        return "uint16_t"
    if type_name == "u32":
        return "uint32_t"
    if type_name == "u64":
        return "uint64_t"
    if type_name == "integer":
        return "int32_t"
    if type_name in {"number", "f64"}:
        return "double"
    if type_name == "f32":
        return "float"
    if type_name == "boolean":
        return "bool"
    if type_name in {"enum", "string", "json"}:
        return "std::string"
    return type_name


_SCALARS = {
    "int8_t",
    "int16_t",
    "int32_t",
    "int64_t",
    "uint8_t",
    "uint16_t",
    "uint32_t",
    "uint64_t",
    "bool",
    "double",
    "float",
}


def _is_scalar_type(type_name: str) -> bool:
    return type_name in _SCALARS


def _get_indent(level: int) -> str:
    return " " * (4 * level)


def _get_array_element_type(field: FieldConstraint) -> str:
    if field.is_external_type and field.external_type_info:
        return field.external_type_info.gen_type
    if not field.element_type:
        return _get_primitive_type_name(field.type)
    if field.is_custom_type:
        return field.element_type
    return _get_primitive_type_name(field.element_type)


def _get_base_field_type(field: FieldConstraint) -> str:
    if field.is_array:
        return f"std::vector<{_get_array_element_type(field)}>"
    if field.is_external_type and field.external_type_info:
        return field.external_type_info.gen_type
    if field.is_custom_type:
        # Store custom types as shared_ptr for required fields
        return f"std::shared_ptr<{field.type}>"
    if field.type == "integer_enum" and field.enum_ref:
        return f"{_GENERATED_NS}::{field.enum_ref}"
    if field.type == "string_enum" and field.enum_ref:
        return f"{_GENERATED_NS}::{field.enum_ref}"
    return _get_primitive_type_name(field.type)


def _get_member_type(field: FieldConstraint) -> str:
    base = _get_base_field_type(field)
    if not field.is_required:
        # Nested objects (custom, non-array) are stored as shared_ptr, whose null
        # state already encodes "absent". Wrapping them in std::optional would
        # needlessly change the accessor API (CPtr) and break callers, so only
        # scalars and arrays are wrapped.
        if field.is_custom_type and not field.is_array:
            return base
        return f"std::optional<{base}>"
    return base


def _get_reader_method_for_cpp_type(cpp_type: str) -> str:
    """Map a C++ primitive type name to its IDataReader getter method."""
    methods = {
        "std::string": "getStringField",
        "bool": "getBoolField",
        "double": "getF64Field",
        "float": "getF32Field",
        "uint8_t": "getUInt8Field",
        "uint16_t": "getUInt16Field",
        "uint32_t": "getUInt32Field",
        "uint64_t": "getUInt64Field",
        "int8_t": "getInt8Field",
        "int16_t": "getInt16Field",
        "int32_t": "getInt32Field",
        "int64_t": "getInt64Field",
    }
    return methods.get(cpp_type, "getStringField")


def _get_writer_method_for_cpp_type(cpp_type: str) -> str:
    """Map a C++ primitive type name to its IDataWriter setter method (on 'writer')."""
    methods = {
        "std::string": "writer.setStringField",
        "bool": "writer.setBoolField",
        "double": "writer.setF64Field",
        "float": "writer.setF32Field",
        "uint8_t": "writer.setUInt8Field",
        "uint16_t": "writer.setUInt16Field",
        "uint32_t": "writer.setUInt32Field",
        "uint64_t": "writer.setUInt64Field",
        "int8_t": "writer.setInt8Field",
        "int16_t": "writer.setInt16Field",
        "int32_t": "writer.setInt32Field",
        "int64_t": "writer.setInt64Field",
    }
    return methods.get(cpp_type, "writer.setStringField")


def _build_writer_call(field: FieldConstraint, member_expr: str) -> str:
    if field.type == "json":
        return f"writer.setRawJsonField(\"{field.field_name}\", {member_expr})"
    # External types: unwrap gen_type → transport primitive, then write transport value
    if field.is_external_type and field.external_type_info:
        ext = field.external_type_info
        # Parenthesize if member_expr starts with '*' (optional dereference)
        safe_expr = f"({member_expr})" if member_expr.startswith("*") else member_expr
        unwrapped = ext.unwrap.replace("{value}", safe_expr)
        primitive = _get_primitive_type_name(ext.transport_type)
        writer_method = _get_writer_method_for_cpp_type(primitive)
        return f"{writer_method}(\"{field.field_name}\", {unwrapped})"
    if field.type == "integer_enum" and field.enum_ref:
        return (
            f"writer.setInt64Field(\"{field.field_name}\", "
            f"static_cast<std::underlying_type_t<{_GENERATED_NS}::{field.enum_ref}>>({member_expr}))"
        )
    if field.type == "string_enum" and field.enum_ref:
        return (
            f"writer.setStringField(\"{field.field_name}\", "
            f"std::string({_GENERATED_NS}::toString({member_expr}).value_or(\"\")))"
        )

    primitive = _get_primitive_type_name(field.type)

    if primitive == "std::string":
        return f"writer.setStringField(\"{field.field_name}\", {member_expr})"
    if primitive == "bool":
        return f"writer.setBoolField(\"{field.field_name}\", {member_expr})"
    if primitive == "double":
        return f"writer.setF64Field(\"{field.field_name}\", {member_expr})"
    if primitive == "float":
        return f"writer.setF32Field(\"{field.field_name}\", {member_expr})"
    if primitive == "uint8_t":
        return f"writer.setUInt8Field(\"{field.field_name}\", {member_expr})"
    if primitive == "uint16_t":
        return f"writer.setUInt16Field(\"{field.field_name}\", {member_expr})"
    if primitive == "uint32_t":
        return f"writer.setUInt32Field(\"{field.field_name}\", {member_expr})"
    if primitive == "uint64_t":
        return f"writer.setUInt64Field(\"{field.field_name}\", {member_expr})"
    if primitive == "int8_t":
        return f"writer.setInt8Field(\"{field.field_name}\", {member_expr})"
    if primitive == "int16_t":
        return f"writer.setInt16Field(\"{field.field_name}\", {member_expr})"
    if primitive == "int32_t":
        return f"writer.setInt32Field(\"{field.field_name}\", {member_expr})"
    if primitive == "int64_t":
        return f"writer.setInt64Field(\"{field.field_name}\", {member_expr})"
    return f"writer.setStringField(\"{field.field_name}\", std::to_string({member_expr}))"


def _to_camel_case(snake: str) -> str:
    """Convert snake_case field name to camelCase for generated C++ local variable names."""
    parts = snake.split('_')
    return parts[0] + ''.join(p.capitalize() for p in parts[1:])


def _build_reader_call(field: FieldConstraint, member_expr: str, reader_var: str = "adapter") -> str:
    if field.type == "json":
        return f"{reader_var}.getRawJsonField(\"{field.field_name}\", {member_expr})"
    primitive = _get_primitive_type_name(field.type)

    if primitive == "std::string":
        return f"{reader_var}.getStringField(\"{field.field_name}\", {member_expr})"
    if primitive == "bool":
        return f"{reader_var}.getBoolField(\"{field.field_name}\", {member_expr})"
    if primitive == "double":
        return f"{reader_var}.getF64Field(\"{field.field_name}\", {member_expr})"
    if primitive == "float":
        return f"{reader_var}.getF32Field(\"{field.field_name}\", {member_expr})"
    if primitive == "uint8_t":
        return f"{reader_var}.getUInt8Field(\"{field.field_name}\", {member_expr})"
    if primitive == "uint16_t":
        return f"{reader_var}.getUInt16Field(\"{field.field_name}\", {member_expr})"
    if primitive == "uint32_t":
        return f"{reader_var}.getUInt32Field(\"{field.field_name}\", {member_expr})"
    if primitive == "uint64_t":
        return f"{reader_var}.getUInt64Field(\"{field.field_name}\", {member_expr})"
    if primitive == "int8_t":
        return f"{reader_var}.getInt8Field(\"{field.field_name}\", {member_expr})"
    if primitive == "int16_t":
        return f"{reader_var}.getInt16Field(\"{field.field_name}\", {member_expr})"
    if primitive == "int32_t":
        return f"{reader_var}.getInt32Field(\"{field.field_name}\", {member_expr})"
    if primitive == "int64_t":
        return f"{reader_var}.getInt64Field(\"{field.field_name}\", {member_expr})"
    return f"{reader_var}.getStringField(\"{field.field_name}\", {member_expr})"


def _generate_validator_member(field: FieldConstraint) -> str:
    # Handle nested object fields (marked by _resolve_field_refs)
    if field.is_nested_object and not field.is_array:
        var_name = f"{field.field_name}Validator_"
        is_optional = "true" if not field.is_required else "false"
        is_nullable = "true" if field.is_nullable else "false"
        validator_type = f"{field.nested_object_type}Validator"
        return f"boxpp::NestedObjectFieldValidator<{validator_type}> {var_name}" + "{" + f'"{field.field_name}", {is_optional}, {is_nullable}' + "};"
    
    # Skip non-array custom types (these are handled as nested objects above if they have refs)
    if field.is_custom_type and not field.is_array:
        return ""
    
    # Skip plain object fields without ref
    if field.type == "object":
        return ""

    var_name = f"{field.field_name}Validator_"
    is_optional = "true" if not field.is_required else "false"
    is_nullable = "true" if field.is_nullable else "false"

    if field.is_array:
        # Choose a type-specific array validator when possible, otherwise fall back to
        # shape-only validation. Typed arrays use the scalar field validators directly as
        # element validators; ArrayFieldValidator adapts them internally.
        array_validator_class = "boxpp::ArrayFieldValidator<boxpp::AnyElementValidator>"
        if field.type == "string":
            array_validator_class = (
                "boxpp::ArrayFieldValidator<boxpp::StringFieldValidator>"
            )
        elif field.type in {"i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64", "integer"}:
            array_validator_class = (
                "boxpp::ArrayFieldValidator<boxpp::IntegerFieldValidator<int64_t>>"
            )
        elif field.type in {"bool", "boolean"}:
            array_validator_class = (
                "boxpp::ArrayFieldValidator<boxpp::BoolFieldValidator>"
            )
        elif field.type in {"double", "number"}:
            array_validator_class = (
                "boxpp::ArrayFieldValidator<boxpp::DoubleFieldValidator<double>>"
            )
        # <ArrayValidatorClass> name{"field", minLen?, maxLen?}
        code = f'{array_validator_class} {var_name}{{"{field.field_name}"'
        if field.min_length is not None or field.max_length is not None:
            if field.min_length is not None:
                code += (
                    f", std::make_optional(static_cast<size_t>({field.min_length}))"
                )
            else:
                code += ", std::nullopt"
            if field.max_length is not None:
                code += (
                    f", std::make_optional(static_cast<size_t>({field.max_length}))"
                )
            else:
                code += ", std::nullopt"
        else:
            code += ", std::nullopt, std::nullopt"
        code += f", {is_optional}, {is_nullable}" + "};"
        return code

    validator_class = _get_validator_class(field.type)

    if field.type == "string":
        # boxpp::StringFieldValidator name{"field", pattern/len/example...}
        code = f"{validator_class} {var_name}" + "{" + f'"{field.field_name}"'
        if field.pattern:
            code += f", R\"({field.pattern})\""
        else:
            code += ", std::nullopt"
        if field.min_length is not None or field.max_length is not None:
            min_len = field.min_length if field.min_length is not None else 0
            max_len = field.max_length if field.max_length is not None else 255
            code += f", {min_len}, {max_len}"
        else:
            code += ", std::nullopt, std::nullopt"
        if field.example:
            esc = _escape_string(field.example)
            code += f', std::optional<std::string>("{esc}")'
        else:
            code += ", std::nullopt"
        code += f", {is_optional}, {is_nullable}" + "};"
        return code
    if field.type == "json":
        return (
            f"boxpp::JsonFieldValidator {var_name}" + "{" + f'"{field.field_name}", {is_optional}, {is_nullable}' + "};" 
        )
    if field.type == "enum":
        values = ", ".join(f'"{v}"' for v in field.enum_values)
        code = (
            f"boxpp::EnumStringFieldValidator {var_name}" + "{" + f'"{field.field_name}", {{' + values + "}"
        )
        if field.example:
            esc = _escape_string(field.example)
            code += f', true, "{esc}"'
        code += "};"
        return code
    if field.type == "integer_enum":
        if not field.enum_ref:
            return ""
        return (
            f"boxpp::IntegerEnumFieldValidator<{_GENERATED_NS}::{field.enum_ref}> {var_name}"
            + "{"
            + f'"{field.field_name}", {is_optional}, {is_nullable}'
            + "};"
        )
    if field.type == "string_enum":
        if not field.enum_ref:
            return ""
        # For string_enum, we need to manually list the values for now
        # TODO: Auto-extract from generated enum header
        values = ""
        if field.enum_ref == "UserRole":
            values = '"Admin", "Moderator", "User", "Guest"'
        return (
            f"boxpp::StringEnumFieldValidator {var_name}"
            + "{"
            + f'"{field.field_name}", {{' + values + f"}}, true, \"\", {is_optional}, {is_nullable}" 
            + "};"
        )
    if field.type in {
        "i8",
        "i16",
        "i32",
        "i64",
        "u8",
        "u16",
        "u32",
        "u64",
        "integer",
    }:
        min_val = field.min_value if field.min_value is not None else 0
        max_val = field.max_value if field.max_value is not None else 2**31 - 1
        int_type = _determine_integer_type_from_name(field.type, min_val, max_val)
        parts = [
            f'boxpp::IntegerFieldValidator<{int_type}> {var_name}'
            + "{"
            + f'"{field.field_name}"',
        ]
        if field.min_value is not None or field.max_value is not None:
            if field.min_value is not None:
                parts.append(
                    f", std::make_optional(static_cast<{int_type}>({min_val}))"
                )
            else:
                parts.append(", std::nullopt")
            if field.max_value is not None:
                parts.append(
                    f", std::make_optional(static_cast<{int_type}>({max_val}))"
                )
            else:
                parts.append(", std::nullopt")
        else:
            parts.append(", std::nullopt, std::nullopt")
        parts.append(f", {is_optional}, {is_nullable}" + "};")
        return "".join(parts)
    if field.type in {"bool", "boolean"}:
        return (
            f'boxpp::BoolFieldValidator {var_name}'
            + "{" 
            + f'"{field.field_name}", {is_optional}, {is_nullable}'
            + "};"
        )
    if field.type in {"f64", "f32", "double", "number"}:
        float_type = "float" if field.type == "f32" else "double"
        parts = [
            f'boxpp::DoubleFieldValidator<{float_type}> {var_name}'
            + "{"
            + f'"{field.field_name}"',
        ]
        if field.min_value is not None or field.max_value is not None:
            if field.min_value is not None:
                parts.append(
                    f", std::make_optional(static_cast<{float_type}>({field.min_value}))"
                )
            else:
                parts.append(", std::nullopt")
            if field.max_value is not None:
                parts.append(
                    f", std::make_optional(static_cast<{float_type}>({field.max_value}))"
                )
            else:
                parts.append(", std::nullopt")
        else:
            parts.append(", std::nullopt, std::nullopt")
        parts.append(f", {is_optional}, {is_nullable}" + "};")
        return "".join(parts)

    return ""


def _get_validator_class(swagger_type: str) -> str:
    if swagger_type in {"i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64", "integer"}:
        return "boxpp::IntegerFieldValidator<int32_t>"
    if swagger_type == "enum":
        return "boxpp::EnumStringFieldValidator"
    if swagger_type in {"bool", "boolean"}:
        return "boxpp::BoolFieldValidator"
    if swagger_type == "json":
        return "boxpp::JsonFieldValidator"
    return "boxpp::StringFieldValidator"


def _generate_validator_members(defn: SwaggerObjectDef) -> str:
    seen = set()
    lines: List[str] = []
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        member_decl = _generate_validator_member(f)
        if member_decl:
            lines.append(f"    {member_decl}")
    return "\n".join(lines)


def _generate_constructor_body(defn: SwaggerObjectDef) -> str:
    seen = set()
    lines: List[str] = []
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if not _generate_validator_member(f):
            continue
        var_name = f"{f.field_name}Validator_"
        lines.append(f"    boxpp::ObjectValidatorBase::registerValidator({var_name});")
    if lines:
        return "\n".join(lines) + "\n"
    return ""


def _create_param_fields(defn: SwaggerObjectDef) -> List[FieldConstraint]:
    """Fields in the order of the static create(...) parameters (see _generate_static_create_decls)."""
    out: List[FieldConstraint] = []
    seen: set = set()
    for group in ("scalar", "nested", "array"):
        for f in defn.fields:
            if (group, f.field_name) in seen:
                continue
            seen.add((group, f.field_name))
            kind = "array" if f.is_array else ("nested" if f.is_custom_type else "scalar")
            if kind == group:
                out.append(f)
    return out


def _upcast_value(expr: str, df: FieldConstraint, bf: FieldConstraint) -> str:
    """A derived model's field value converted to the parent field's C++ type."""
    d_type = df.external_type_info.gen_type if (df.is_external_type and df.external_type_info) else None
    b_type = bf.external_type_info.gen_type if (bf.is_external_type and bf.external_type_info) else None
    if d_type == b_type or not df.strong_type:
        return expr
    if bf.strong_type:
        return f"boxpp::detail::StrongTypeAccess::make<{bf.strong_type}>(({expr}).value())"
    return f"({expr}).value()"


def _upcast_arg(df: FieldConstraint, bf: FieldConstraint) -> str:
    """The parent's create() argument for one field, from `model`."""
    getter = f"model.{df.field_name}()"
    needs_conversion = _upcast_value("x", df, bf) != "x"
    if not needs_conversion:
        if bf.is_custom_type or df.is_required == bf.is_required:
            return getter
        return f"{_get_member_type(bf)}({getter})"  # required → optional
    elem_type = _get_array_element_type(bf) if bf.is_array else _get_base_field_type(bf)
    if bf.is_array:
        conv = _upcast_value("e", df, bf)
        build = (f"[&](const auto& v) {{ std::vector<{elem_type}> out; out.reserve(v.size()); "
                 f"for (const auto& e : v) out.push_back({conv}); return out; }}")
        if df.is_required:
            value = f"{build}({getter})"
            return value if bf.is_required else f"std::optional<std::vector<{elem_type}>>({value})"
        return (f"({getter} ? std::optional<std::vector<{elem_type}>>({build}(*{getter})) "
                f": std::optional<std::vector<{elem_type}>>())")
    if df.is_required:
        value = _upcast_value(getter, df, bf)
        return value if bf.is_required else f"std::optional<{elem_type}>({value})"
    return (f"({getter} ? std::optional<{elem_type}>({_upcast_value('*' + getter, df, bf)}) "
            f": std::optional<{elem_type}>())")


def _generate_upcast(defn: SwaggerObjectDef) -> Tuple[str, str]:
    """(declaration, definition) of `static std::shared_ptr<Parent> toParent(const Model&)`."""
    if not _derivation_parent or _derivation_parent_def is None:
        return "", ""
    parent = _derivation_parent
    model = defn.object_name
    validator = f"{model}Validator"
    by_name = {f.field_name: f for f in defn.fields + defn.consts}
    consts = {c.field_name for c in defn.consts if _const_is_string(c)}
    args = [f"std::string(model.{bf.field_name}())" if bf.field_name in consts else _upcast_arg(by_name[bf.field_name], bf)
            for bf in _create_param_fields(_derivation_parent_def)]
    decl = (f"    /// The {parent} this {model} derives from (spec `type: {parent}`). Every {model} is a\n"
            f"    /// valid {parent}, so this always succeeds; it is the only conversion between them.\n"
            f"    static std::shared_ptr<{parent}> to{parent}(const {model}& model);\n\n")
    body = ",\n        ".join(args)
    definition = (f"inline std::shared_ptr<{parent}> {validator}::to{parent}(const {model}& model)\n{{\n"
                  f"    return {parent}Validator::create(\n        {body}).model;\n}}\n\n")
    return decl, definition


def _generate_header(defn: SwaggerObjectDef) -> str:
    """Generate validator header that implements IModelValidator<Model>.
    
    The validator serves as factory (create methods) and serializer (write method).
    """
    model_name = defn.object_name
    class_name = f"{model_name}Validator"
    members = _generate_validator_members(defn)
    ctor_body = _generate_constructor_body(defn)
    
    # Collect dependencies
    deps = _collect_custom_type_dependencies(defn)
    enum_deps = _collect_enum_dependencies(defn)
    nested_deps = _collect_nested_object_dependencies(defn)
    
    # Generate validator implementations (to be placed after model include)
    create_from_params_impl = _generate_create_from_params_impl(defn)
    create_from_reader_impl = _generate_create_from_reader_impl(defn)
    write_impl = _generate_write_impl(defn)
    
    out = []
    out.append("// Auto-generated by model_validator_code_generator v{__version__} — DO NOT EDIT\n#pragma once\n\n")
    out.append("#include <boxpp/model/model_validator.hpp>\n")
    out.append("#include <boxpp/validators/object/object_validator_base.hpp>\n")
    out.append("#include <boxpp/validators/field/integer_field_validator.hpp>\n")
    out.append("#include <boxpp/validators/field/string_validator.hpp>\n")
    out.append("#include <boxpp/validators/field/bool_field_validator.hpp>\n")
    out.append("#include <boxpp/validators/field/string_enum_field_validator.hpp>\n")
    out.append("#include <boxpp/validators/field/integer_enum_field_validator.hpp>\n")
    out.append("#include <boxpp/validators/field/double_field_validator.hpp>\n")
    out.append("#include <boxpp/validators/field/json_field_validator.hpp>\n")
    out.append("#include <boxpp/validators/field/array_field_validator.hpp>\n")
    out.append("#include <boxpp/validators/field/nested_object_field_validator.hpp>\n")  # Always include for friend declaration
    out.append("#include <boxpp/adapters/data_reader.hpp>\n")
    out.append("#include <boxpp/adapters/data_writer.hpp>\n")
    out.append("#include <boxpp/adapters/reader_factory.hpp>\n")
    out.append("#include <boxpp/adapters/adapter_registry.hpp>\n")

    # Check for array or nested-object fields (need nlohmann for serialization)
    has_custom_array = any(f.is_array and f.is_custom_type for f in defn.fields)
    has_prim_array = any(f.is_array and not f.is_custom_type for f in defn.fields)
    has_nested_obj = any(not f.is_array and f.is_custom_type for f in defn.fields)
    if has_custom_array or has_prim_array or has_nested_obj:
        out.append("#include <nlohmann/json.hpp>\n")
    if has_custom_array or has_nested_obj:
        out.append("#include <boxpp/adapters/json/nlohmann/nlohmann_writer.hpp>\n")

    # Add nested validator includes for dependencies (non-array custom types)
    if nested_deps:
        for nested_type in nested_deps:
            out.append(f"#include \"{nested_type}Validator.hpp\"\n")

    # Add validator includes for array element custom types
    if has_custom_array:
        for f in defn.fields:
            if f.is_array and f.is_custom_type:
                elem_type = f.element_type or f.type
                if elem_type and f"{elem_type}Validator" not in (f"{t}Validator" for t in nested_deps):
                    out.append(f"#include \"{elem_type}Validator.hpp\"\n")
    
    # Add generated enum includes
    for enum_type in enum_deps:
        out.append(f"#include \"enums/{enum_type}.hpp\"\n")
    
    # Add external type includes (e.g. <chrono>)
    for ext_inc in _collect_external_type_includes(defn):
        out.append(f"#include {ext_inc}\n")

    # Derived model: the parent's validator (for the upcast)
    if _derivation_parent:
        out.append(f"#include \"{_derivation_parent}Validator.hpp\"\n")
        out.append("#include <vector>\n")
    
    out.append("#include <cstdint>\n")
    out.append("#include <memory>\n")
    out.append("#include <optional>\n")
    out.append("#include <sstream>\n")
    out.append("#include <boxpp/validators/error_list.hpp>\n")
    out.append("#include <boxpp/validators/error_list.hpp>\n")
    out.append("#include <string>\n")
    out.append("#include <utility>\n")
    if any(f.type == "integer_enum" for f in defn.fields):
        out.append("#include <type_traits>\n")
    out.append("\n")
    
    # Forward declare the model class
    out.append(f"class {model_name};\n\n")
    
    out.append(f"class {class_name} : public boxpp::ObjectValidatorBase, public boxpp::IModelValidator<{model_name}> {{\n")
    
    # Friend declarations for internal components that need to instantiate validators
    out.append(f"    template <typename> friend class boxpp::NestedObjectFieldValidator;\n")
    out.append(f"    template <typename> friend class boxpp::ArrayFieldValidator;\n")
    out.append(f"    template <typename> friend struct boxpp::detail::ElementValidatorInvoker;\n\n")
    
    out.append("public:\n")

    # Static create from params (public API) — declaration only
    out.append(_generate_static_create_decls(defn))
    out.append("\n")

    # Static create from Reader + source (template, public API) — declaration only
    out.append(f"    template <typename Reader, typename Source>\n")
    out.append(f"    static CreateResult create(const Source& source);\n\n")

    # Static create from pre-constructed reader (template, public API) — declaration only
    out.append(f"    template <typename Reader>\n")
    out.append(f"    static CreateResult create(Reader& reader);\n\n")

    # Static write<OutputT> — declaration only
    out.append(f"    template <typename OutputT>\n")
    out.append(f"    static boxpp::WriteResult<OutputT> write(const {model_name}& model, std::string_view mimeType);\n\n")

    # Static write(model, writer) — declaration only
    out.append(f"    static boxpp::WriteResult<> write(const {model_name}& model, boxpp::IDataWriter& writer);\n\n")

    upcast_decl, upcast_def = _generate_upcast(defn)
    if upcast_decl:
        out.append(upcast_decl)

    # Public: virtual override, createFromReader, and constructor (needed for external instantiation)
    out.append(f"    CreateResult create(boxpp::IDataReader& reader) override;\n\n")
    out.append(f"    CreateResult createFromReader(boxpp::IDataReader& reader);\n\n")
    out.append(f"    {class_name}();\n\n")

    out.append("private:\n")

    # Field validators (private)
    if members:
        out.append(members + "\n\n")

    # Private instance methods — declarations only
    out.append(_generate_create_from_params_decl(defn))
    out.append("\n")
    out.append(f"    boxpp::WriteResult<> writeImpl(const {model_name}& model, boxpp::IDataWriter& writer) const;\n")

    out.append("};\n\n")

    # Out-of-class definitions (don't need full model type)
    out.append(_generate_static_create_def(defn))
    out.append("\n")

    out.append(f"template <typename Reader, typename Source>\n")
    out.append(f"inline {class_name}::CreateResult {class_name}::create(const Source& source)\n")
    out.append(f"{{\n")
    out.append(f"    Reader reader(source);\n")
    out.append(f"    {class_name} validator;\n")
    out.append(f"    return validator.createFromReader(reader);\n")
    out.append(f"}}\n\n")

    out.append(f"template <typename Reader>\n")
    out.append(f"inline {class_name}::CreateResult {class_name}::create(Reader& reader)\n")
    out.append(f"{{\n")
    out.append(f"    {class_name} validator;\n")
    out.append(f"    return validator.createFromReader(reader);\n")
    out.append(f"}}\n\n")

    out.append(f"template <typename OutputT>\n")
    out.append(f"inline boxpp::WriteResult<OutputT> {class_name}::write(const {model_name}& model, std::string_view mimeType)\n")
    out.append(f"{{\n")
    out.append(f"    OutputT output{{}};\n")
    out.append(f"    auto writer = boxpp::AdapterRegistry::instance().createWriter(mimeType, output);\n")
    out.append(f"    if (!writer)\n")
    out.append(f"        return {{ \"No writer registered for MIME type: \" + std::string(mimeType) }};\n")
    out.append(f"    auto base = write(model, *writer);\n")
    out.append(f"    if (base.error)\n")
    out.append(f"        return {{ base.error }};\n")
    out.append(f"    return {{ std::nullopt, base.id, std::move(output) }};\n")
    out.append(f"}}\n\n")

    out.append(f"inline boxpp::WriteResult<> {class_name}::write(const {model_name}& model, boxpp::IDataWriter& writer)\n")
    out.append(f"{{\n")
    out.append(f"    {class_name} validator;\n")
    out.append(f"    auto result = validator.writeImpl(model, writer);\n")
    out.append(f"    if (result.ok())\n")
    out.append(f"        result.id = writer.commit();\n")
    out.append(f"    return result;\n")
    out.append(f"}}\n\n")

    out.append(f"inline {class_name}::{class_name}()\n")
    out.append(f"{{\n")
    if ctor_body:
        out.append(ctor_body)
    out.append(f"}}\n\n")

    out.append(f"inline {class_name}::CreateResult {class_name}::create(boxpp::IDataReader& reader)\n")
    out.append(f"{{\n")
    out.append(f"    return createFromReader(reader);\n")
    out.append(f"}}\n\n")

    out.append(f"#include \"{model_name}.hpp\"\n\n")
    out.append(create_from_params_impl)
    out.append(create_from_reader_impl)
    out.append(write_impl)
    if upcast_def:
        out.append("\n" + upcast_def)

    return "".join(out)


def _generate_static_create_decls(defn: SwaggerObjectDef) -> str:
    """Generate static create method declarations."""
    model_name = defn.object_name
    class_name = f"{model_name}Validator"
    
    out = []
    
    # Static create from params - primitives first, then nested objects
    seen = set()
    parts: List[str] = []
    param_names = []
    # First add primitive fields
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if f.is_array or f.is_custom_type:
            continue
        member_type = _get_member_type(f)
        param_names.append(f.field_name)
        if parts:
            parts.append(", ")
        base = _get_base_field_type(f)
        if _is_scalar_type(base) and f.is_required:
            parts.append(f"{base} {f.field_name}")
        else:
            parts.append(f"const {member_type}& {f.field_name}")
    # Then add nested object parameters
    seen_nested = set()
    for f in defn.fields:
        if f.field_name in seen_nested:
            continue
        seen_nested.add(f.field_name)
        if f.is_custom_type and not f.is_array:
            nested_type = f.type.replace("optional<", "").rstrip(">") if not f.is_required else f.type
            param_names.append(f.field_name)
            if parts:
                parts.append(", ")
            parts.append(f"std::shared_ptr<{nested_type}> {f.field_name}")
    # Then add array parameters
    seen_arr = set()
    for f in defn.fields:
        if f.field_name in seen_arr:
            continue
        seen_arr.add(f.field_name)
        if not f.is_array:
            continue
        member_type = _get_member_type(f)
        param_names.append(f.field_name)
        if parts:
            parts.append(", ")
        parts.append(f"const {member_type}& {f.field_name}")
    
    params = "".join(parts) if parts else ""
    
    # Static create from direct params — declaration only
    out.append(f"    static CreateResult create({params});\n")
    
    return "".join(out)


def _generate_static_create_def(defn: SwaggerObjectDef) -> str:
    """Generate out-of-class definition for static create(params) method."""
    model_name = defn.object_name
    class_name = f"{model_name}Validator"

    seen = set()
    parts: List[str] = []
    param_names = []
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if f.is_array or f.is_custom_type:
            continue
        member_type = _get_member_type(f)
        param_names.append(f.field_name)
        if parts:
            parts.append(", ")
        base = _get_base_field_type(f)
        if _is_scalar_type(base) and f.is_required:
            parts.append(f"{base} {f.field_name}")
        else:
            parts.append(f"const {member_type}& {f.field_name}")
    seen_nested = set()
    for f in defn.fields:
        if f.field_name in seen_nested:
            continue
        seen_nested.add(f.field_name)
        if f.is_custom_type and not f.is_array:
            nested_type = f.type.replace("optional<", "").rstrip(">") if not f.is_required else f.type
            param_names.append(f.field_name)
            if parts:
                parts.append(", ")
            parts.append(f"std::shared_ptr<{nested_type}> {f.field_name}")
    seen_arr = set()
    for f in defn.fields:
        if f.field_name in seen_arr:
            continue
        seen_arr.add(f.field_name)
        if not f.is_array:
            continue
        member_type = _get_member_type(f)
        param_names.append(f.field_name)
        if parts:
            parts.append(", ")
        parts.append(f"const {member_type}& {f.field_name}")

    params = "".join(parts) if parts else ""

    out = []
    out.append(f"inline {class_name}::CreateResult {class_name}::create({params})\n")
    out.append(f"{{\n")
    out.append(f"    {class_name} validator;\n")
    if param_names:
        out.append(f"    return validator.createFromMemory({', '.join(param_names)});\n")
    else:
        out.append(f"    return validator.createFromMemory();\n")
    out.append(f"}}\n")
    return "".join(out)


def _generate_create_from_params_decl(defn: SwaggerObjectDef) -> str:
    """Generate declaration for createFromMemory(params...) method."""
    seen = set()
    parts: List[str] = []
    # First add primitive fields
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if f.is_array or f.is_custom_type:
            continue
        member_type = _get_member_type(f)
        if parts:
            parts.append(", ")
        base = _get_base_field_type(f)
        if _is_scalar_type(base) and f.is_required:
            parts.append(f"{base} {f.field_name}")
        else:
            parts.append(f"const {member_type}& {f.field_name}")
    # Then add nested object parameters
    seen_nested = set()
    for f in defn.fields:
        if f.field_name in seen_nested:
            continue
        seen_nested.add(f.field_name)
        if f.is_custom_type and not f.is_array:
            nested_type = f.type.replace("optional<", "").rstrip(">") if not f.is_required else f.type
            if parts:
                parts.append(", ")
            parts.append(f"std::shared_ptr<{nested_type}> {f.field_name}")
    # Then add array parameters
    seen_arr = set()
    for f in defn.fields:
        if f.field_name in seen_arr:
            continue
        seen_arr.add(f.field_name)
        if not f.is_array:
            continue
        member_type = _get_member_type(f)
        if parts:
            parts.append(", ")
        parts.append(f"const {member_type}& {f.field_name}")
    if not parts:
        return "    CreateResult createFromMemory();\n"
    return "    CreateResult createFromMemory(" + "".join(parts) + ");\n"


def _collect_custom_type_dependencies(defn: SwaggerObjectDef) -> List[str]:
    """Collect custom type (model) dependencies, excluding enums."""
    deps = set()
    enum_deps = set(_collect_enum_dependencies(defn))
    for f in defn.fields:
        dependency = ""
        if f.is_array and f.is_custom_type:
            dependency = f.element_type or f.type
        elif f.is_custom_type:
            dependency = f.type
        if dependency and dependency not in enum_deps:
            deps.add(dependency)
    return sorted(deps)


def _collect_nested_object_dependencies(defn: SwaggerObjectDef) -> List[str]:
    """Collect nested object types that need validators included."""
    deps = set()
    for f in defn.fields:
        if f.is_nested_object and f.nested_object_type:
            deps.add(f.nested_object_type)
    return sorted(deps)


def _collect_enum_dependencies(defn: SwaggerObjectDef) -> List[str]:
    """Collect enum types referenced by integer_enum, string_enum fields, or custom types that are actually enums."""
    enum_deps = set()
    for f in defn.fields:
        if f.type in {"integer_enum", "string_enum"} and f.enum_ref:
            enum_deps.add(f.enum_ref)
        # Also check if a custom type is actually an enum by checking the generated/enums folder
        elif f.is_custom_type:
            type_to_check = f.element_type if (f.is_array and f.element_type) else f.type
            if type_to_check:
                # Check if this type exists as an enum
                # Assume enums are in ../generated/enums/ relative to models output
                enum_path = os.path.join(os.path.dirname(__file__), "..", "tests", "generated", "enums", f"{type_to_check}.hpp")
                if os.path.exists(enum_path):
                    enum_deps.add(type_to_check)
    return sorted(enum_deps)


def _collect_external_type_includes(defn: SwaggerObjectDef) -> List[str]:
    """Collect unique C++ include directives needed for external types in this model."""
    includes = set()
    for f in defn.fields:
        if f.is_external_type and f.external_type_info and f.external_type_info.include:
            inc = f.external_type_info.include.strip()
            # Ensure the path is wrapped with <> or "" for the #include directive
            if not (inc.startswith('<') or inc.startswith('"')):
                inc = f'"{inc}"'
            includes.add(inc)
    return sorted(includes)


def _generate_value_ctor_decl(defn: SwaggerObjectDef) -> str:
    """Generate constructor taking only required fields."""
    class_name = defn.object_name
    seen = set()
    parts: List[str] = []
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if not f.is_required:
            continue
        base = _get_base_field_type(f)
        if parts:
            parts.append(", ")
        if _is_scalar_type(base):
            parts.append(f"{base} {f.field_name}")
        else:
            parts.append(f"{base}&& {f.field_name}")
    if not parts:
        return ""
    return f"    {class_name}(" + "".join(parts) + ");"


def _generate_value_ctor(defn: SwaggerObjectDef) -> str:
    decl = _generate_value_ctor_decl(defn)
    if not decl:
        return ""
    class_name = defn.object_name
    seen = set()
    params_parts: List[str] = []
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if not f.is_required:
            continue
        base = _get_base_field_type(f)
        if params_parts:
            params_parts.append(", ")
        if _is_scalar_type(base):
            params_parts.append(f"{base} {f.field_name}")
        else:
            params_parts.append(f"{base}&& {f.field_name}")
    params = "".join(params_parts)
    lines = []
    lines.append(f"inline {class_name}::{class_name}({params})\n")
    
    # Build member initializer list
    initializers = ["validator_()"]
    seen_init = set()
    for f in defn.fields:
        if f.field_name in seen_init:
            continue
        seen_init.add(f.field_name)
        if not f.is_required:
            continue
        member_name = f"{f.field_name}_"
        base = _get_base_field_type(f)
        if _is_scalar_type(base):
            initializers.append(f"{member_name}({f.field_name})")
        else:
            initializers.append(f"{member_name}(std::move({f.field_name}))")
    
    lines.append("    : " + ", ".join(initializers) + " {\n")
    lines.append("}\n\n")
    return "".join(lines)


def _generate_full_ctor_decl(defn: SwaggerObjectDef) -> str:
    """Generate constructor taking ALL fields (required and optional, excluding arrays and custom types)."""
    class_name = defn.object_name
    
    seen = set()
    parts: List[str] = []
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if f.is_array or f.is_custom_type:
            continue
        member_type = _get_member_type(f)
        if parts:
            parts.append(", ")
        # Use const ref for non-scalar types, value for scalars
        base = _get_base_field_type(f)
        if _is_scalar_type(base) and f.is_required:
            parts.append(f"{base} {f.field_name}")
        else:
            parts.append(f"const {member_type}& {f.field_name}")
    if not parts:
        return ""
    return f"    {class_name}(" + "".join(parts) + ");"


def _generate_full_ctor(defn: SwaggerObjectDef) -> str:
    """Generate constructor definition taking ALL fields."""
    decl = _generate_full_ctor_decl(defn)
    if not decl:
        return ""
    class_name = defn.object_name
    seen = set()
    params_parts: List[str] = []
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if f.is_array or f.is_custom_type:
            continue
        member_type = _get_member_type(f)
        base = _get_base_field_type(f)
        if params_parts:
            params_parts.append(", ")
        if _is_scalar_type(base) and f.is_required:
            params_parts.append(f"{base} {f.field_name}")
        else:
            params_parts.append(f"const {member_type}& {f.field_name}")
    params = "".join(params_parts)
    lines = []
    lines.append(f"inline {class_name}::{class_name}({params})\n")
    
    # Build member initializer list
    initializers = ["validator_()"]
    seen_init = set()
    for f in defn.fields:
        if f.field_name in seen_init:
            continue
        seen_init.add(f.field_name)
        if f.is_array or f.is_custom_type:
            continue
        member_name = f"{f.field_name}_"
        initializers.append(f"{member_name}({f.field_name})")
    
    lines.append("    : " + ", ".join(initializers) + " {\n")
    lines.append("}\n\n")
    return "".join(lines)


def _generate_write_definition(defn: SwaggerObjectDef) -> str:
    class_name = defn.object_name
    lines: List[str] = []
    
    # Check if method body will be empty (all fields are arrays or custom types)
    has_writable_fields = False
    for f in defn.fields:
        if not (f.is_array or f.is_custom_type):
            has_writable_fields = True
            break
    
    # Add [[maybe_unused]] if writer parameter won't be used
    if has_writable_fields:
        lines.append(f"inline std::optional<std::string> {class_name}::write(boxpp::IDataWriter& writer) const {{\n")
    else:
        lines.append(f"inline std::optional<std::string> {class_name}::write([[maybe_unused]] boxpp::IDataWriter& writer) const {{\n")
    
    # Generate validation for each field
    lines.append("    std::string errors;\n")
    lines.append("\n")
    
    seen = set()
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        # Skip fields that don't have direct value validators
        if f.is_array or f.is_custom_type:
            continue
        # Skip enum fields - they're validated on read and stored as enum type
        if f.type in {"integer_enum", "string_enum"}:
            continue
        member_name = f"{f.field_name}_"
        validator_name = f"{f.field_name}Validator_"
        
        # Validate field using its validator
        if not f.is_required:
            lines.append(f"    if ({member_name}.has_value()) {{\n")
            lines.append(f"        if (auto err = validator_.{validator_name}.validateValue(*{member_name})) {{\n")
            lines.append('            if (!errors.empty()) errors += "; ";\n')
            lines.append(f"            errors += *err;\n")
            lines.append("        }\n")
            lines.append("    }\n")
        else:
            lines.append(f"    if (auto err = validator_.{validator_name}.validateValue({member_name})) {{\n")
            lines.append('        if (!errors.empty()) errors += "; ";\n')
            lines.append(f"        errors += *err;\n")
            lines.append("    }\n")
    
    lines.append("\n")
    lines.append("    if (!errors.empty()) {\n")
    lines.append("        return errors;\n")
    lines.append("    }\n")
    lines.append("\n")
    
    # Write fields to writer, collecting any errors
    lines.append("    // Write fields to output\n")
    seen = set()
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if f.is_array or f.is_custom_type:
            continue
        member_name = f"{f.field_name}_"
        if not f.is_required:
            lines.append(f"    if ({member_name}.has_value()) {{\n")
            lines.append(f"        if (auto err = {_build_writer_call(f, '*' + member_name)}) {{\n")
            lines.append('            if (!errors.empty()) errors += "; ";\n')
            lines.append(f"            errors += *err;\n")
            lines.append("        }\n")
            lines.append("    }\n")
        else:
            lines.append(f"    if (auto err = {_build_writer_call(f, member_name)}) {{\n")
            lines.append('        if (!errors.empty()) errors += "; ";\n')
            lines.append(f"        errors += *err;\n")
            lines.append("    }\n")
    
    lines.append("\n")
    lines.append("    if (!errors.empty()) {\n")
    lines.append("        return errors;\n")
    lines.append("    }\n")
    lines.append("    return std::nullopt;\n")
    lines.append("}\n")
    return "".join(lines)


def _generate_field_members(defn: SwaggerObjectDef) -> str:
    seen = set()
    lines: List[str] = []
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if f.strong_type and f.is_required and not f.is_array:
            # Strong types have no default constructor; the model's constructor sets every member.
            lines.append(f"    {_get_member_type(f)} {f.field_name}_{{boxpp::detail::StrongTypeAccess::placeholder<{f.strong_type}>()}};\n")
        else:
            lines.append(f"    {_get_member_type(f)} {f.field_name}_{{}};\n")
    return "".join(lines)


def _generate_getter_declarations(defn: SwaggerObjectDef) -> str:
    seen = set()
    lines: List[str] = []
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        lines.append(_generate_getter_declaration(f))
    return "".join(lines)


def _generate_getter_declaration(f: FieldConstraint) -> str:
    """Generate getter declaration (without body) for class definition."""
    # Nested objects (custom, non-array) always expose a CPtr accessor; a null
    # pointer encodes "absent", so optional nested objects share the same API.
    if f.is_custom_type and not f.is_array:
        return f"    {f.type}::CPtr {f.field_name}() const noexcept;\n"
    if not f.is_required:
        return f"    const {_get_member_type(f)}& {f.field_name}() const noexcept;\n"
    base = _get_base_field_type(f)
    if _is_scalar_type(base):
        return f"    {base} {f.field_name}() const noexcept;\n"
    return f"    const {base}& {f.field_name}() const noexcept;\n"


def _generate_getter_implementations(defn: SwaggerObjectDef) -> str:
    """Generate inline getter implementations for the model class."""
    class_name = defn.object_name
    seen = set()
    lines: List[str] = []
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        lines.append(_generate_getter_implementation(class_name, f))
    return "".join(lines)


def _generate_getter_implementation(class_name: str, f: FieldConstraint) -> str:
    """Generate inline getter implementation."""
    member_name = f"{f.field_name}_"
    # Nested objects (custom, non-array) always expose a CPtr accessor.
    if f.is_custom_type and not f.is_array:
        return f"inline {f.type}::CPtr {class_name}::{f.field_name}() const noexcept {{ return {member_name}; }}\n"
    if not f.is_required:
        return_type = f"const {_get_member_type(f)}&"
        return f"inline {return_type} {class_name}::{f.field_name}() const noexcept {{ return {member_name}; }}\n"
    base = _get_base_field_type(f)
    if _is_scalar_type(base):
        return f"inline {base} {class_name}::{f.field_name}() const noexcept {{ return {member_name}; }}\n"
    return f"inline const {base}& {class_name}::{f.field_name}() const noexcept {{ return {member_name}; }}\n"


def _generate_field_assignments_from_reader(defn: SwaggerObjectDef, reader_var: str = "adapter") -> str:
    seen = set()
    lines: List[str] = []
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        
        # Skip arrays for now (not implemented)
        if f.is_array:
            continue
            
        member_name = f"{f.field_name}_"

        if f.type in {"integer_enum", "string_enum"} and f.enum_ref:
            tmp_var = f"tmp_{f.field_name}"
            enum_type = f"{_GENERATED_NS}::{f.enum_ref}"
            if not f.is_required:
                # Optional enum field: use std::optional<T>, getter sets nullopt if missing
                lines.append("    {\n")
                if f.type == "integer_enum":
                    lines.append(f"        std::optional<int64_t> {tmp_var};\n")
                    lines.append(
                        f"        (void){reader_var}.getInt64Field(\"{f.field_name}\", {tmp_var});\n"
                    )
                    lines.append(f"        if ({tmp_var}.has_value()) {{\n")
                    lines.append(
                        f"            auto enumValue = {_GENERATED_NS}::fromInt<{enum_type}>(static_cast<std::underlying_type_t<{enum_type}>>({tmp_var}.value()));\n"
                    )
                else:
                    lines.append(f"        std::optional<std::string> {tmp_var};\n")
                    lines.append(
                        f"        (void){reader_var}.getStringField(\"{f.field_name}\", {tmp_var});\n"
                    )
                    lines.append(f"        if ({tmp_var}.has_value()) {{\n")
                    lines.append(
                        f"            auto enumValue = {_GENERATED_NS}::fromString<{enum_type}>({tmp_var}.value());\n"
                    )
                lines.append("            if (enumValue) {\n")
                lines.append(f"                {member_name} = *enumValue;\n")
                lines.append("            }\n")
                lines.append("        } else {\n")
                lines.append(f"            {member_name} = std::nullopt;\n")
                lines.append("        }\n")
                lines.append("    }\n")
            else:
                # Required enum field
                lines.append("    {\n")
                if f.type == "integer_enum":
                    lines.append(f"        std::optional<int64_t> {tmp_var};\n")
                    lines.append(
                        f"        (void){reader_var}.getInt64Field(\"{f.field_name}\", {tmp_var});\n"
                    )
                    lines.append(f"        if ({tmp_var}.has_value()) {{\n")
                    lines.append(
                        f"            auto enumValue = {_GENERATED_NS}::fromInt<{enum_type}>(static_cast<std::underlying_type_t<{enum_type}>>({tmp_var}.value()));\n"
                    )
                else:
                    lines.append(f"        std::optional<std::string> {tmp_var};\n")
                    lines.append(
                        f"        (void){reader_var}.getStringField(\"{f.field_name}\", {tmp_var});\n"
                    )
                    lines.append(f"        if ({tmp_var}.has_value()) {{\n")
                    lines.append(
                        f"            auto enumValue = {_GENERATED_NS}::fromString<{enum_type}>({tmp_var}.value());\n"
                    )
                lines.append("            if (enumValue) {\n")
                lines.append(f"                {member_name} = *enumValue;\n")
                lines.append("            }\n")
                lines.append("        }\n")
                lines.append("    }\n")
            continue
        
        # Handle custom types (nested objects)
        if f.is_custom_type:
            type_name = f.type
            tmp_var = f"tmp_{f.field_name}"
            if not f.is_required:
                lines.append(f"    if ({reader_var}.hasField(\"{f.field_name}\")) {{\n")
                lines.append(f"        auto {tmp_var} = std::make_shared<{type_name}>();\n")
                lines.append(f"        auto subReader = {reader_var}.getNestedObjectField(\"{f.field_name}\");\n")
                lines.append(f"        if (subReader) {{\n")
                lines.append(f"            auto readError = {tmp_var}->read(*subReader);\n")
                lines.append(f"            if (!readError) {{\n")
                lines.append(f"                {member_name} = {tmp_var};\n")
                lines.append(f"            }}\n")
                lines.append(f"        }}\n")
                lines.append("    } else {\n")
                lines.append(f"        {member_name} = nullptr;\n")
                lines.append("    }\n")
            else:
                lines.append("    {\n")
                lines.append(f"        auto {tmp_var} = std::make_shared<{type_name}>();\n")
                lines.append(f"        auto subReader = {reader_var}.getNestedObjectField(\"{f.field_name}\");\n")
                lines.append(f"        if (subReader) {{\n")
                lines.append(f"            (void){tmp_var}->read(*subReader);\n")
                lines.append(f"        }}\n")
                lines.append(f"        {member_name} = {tmp_var};\n")
                lines.append("    }\n")
            continue
        
        # Handle external types (read transport primitive, wrap to gen_type)
        if f.is_external_type and f.external_type_info:
            ext = f.external_type_info
            transport_primitive = _get_primitive_type_name(f.type)
            tmp_var = f"tmp_{f.field_name}"
            if not f.is_required:
                lines.append(f"    {{\n")
                lines.append(f"        std::optional<{transport_primitive}> {tmp_var};\n")
                lines.append(f"        (void){_build_reader_call(f, tmp_var, reader_var)};\n")
                lines.append(f"        if ({tmp_var}.has_value()) {{\n")
                wrap_expr = ext.wrap.replace("{value}", f"{tmp_var}.value()")
                lines.append(f"            {member_name} = {wrap_expr};\n")
                lines.append("        } else {\n")
                lines.append(f"            {member_name} = std::nullopt;\n")
                lines.append("        }\n")
                lines.append("    }\n")
            else:
                lines.append("    {\n")
                lines.append(f"        std::optional<{transport_primitive}> {tmp_var};\n")
                lines.append(f"        (void){_build_reader_call(f, tmp_var, reader_var)};\n")
                lines.append(f"        if ({tmp_var}.has_value()) {{\n")
                wrap_expr = ext.wrap.replace("{value}", f"{tmp_var}.value()")
                lines.append(f"            {member_name} = {wrap_expr};\n")
                lines.append("        }\n")
                lines.append("    }\n")
            continue

        # Handle primitive types
        primitive = _get_primitive_type_name(f.type)
        tmp_var = f"tmp_{f.field_name}"
        if not f.is_required:
            # Optional field: use std::optional<T> directly, getter sets nullopt if missing
            lines.append(f"    {{\n")
            lines.append(f"        std::optional<{primitive}> {tmp_var};\n")
            lines.append(f"        (void){_build_reader_call(f, tmp_var, reader_var)};\n")
            lines.append(f"        {member_name} = {tmp_var};\n")
            lines.append("    }\n")
        else:
            # Required field: use std::optional<T>, then extract value if present
            lines.append("    {\n")
            lines.append(f"        std::optional<{primitive}> {tmp_var};\n")
            lines.append(f"        (void){_build_reader_call(f, tmp_var, reader_var)};\n")
            lines.append(f"        if ({tmp_var}.has_value()) {{\n")
            lines.append(f"            {member_name} = {tmp_var}.value();\n")
            lines.append("        }\n")
            lines.append("    }\n")
    return "".join(lines)


def _generate_read_method(defn: SwaggerObjectDef) -> str:
    class_name = defn.object_name
    body = _generate_field_assignments_from_reader(defn)
    lines: List[str] = []
    lines.append("template <typename Reader>\n")
    lines.append(
        f"std::optional<std::string> {class_name}::read(const std::string& payload) {{\n"
    )
    lines.append("    Reader adapter(payload);\n")
    lines.append("    auto error = validator_.validate(adapter);\n")
    lines.append("    if (error) {\n")
    lines.append("        return error;\n")
    lines.append("    }\n\n")
    lines.append(body)
    lines.append("    return std::nullopt;\n")
    lines.append("}\n")
    return "".join(lines)


def _generate_read_from_reader_method(defn: SwaggerObjectDef) -> str:
    """Generate read method that takes IDataReader directly."""
    class_name = defn.object_name
    body = _generate_field_assignments_from_reader(defn, "reader")
    lines: List[str] = []
    lines.append(
        f"inline std::optional<std::string> {class_name}::read(boxpp::IDataReader& reader) {{\n"
    )
    lines.append("    auto error = validator_.validate(reader);\n")
    lines.append("    if (error) {\n")
    lines.append("        return error;\n")
    lines.append("    }\n\n")
    lines.append(body)
    lines.append("    return std::nullopt;\n")
    lines.append("}\n")
    return "".join(lines)


def _generate_object_header(defn: SwaggerObjectDef) -> str:
    """Generate immutable model class with private constructor.
    
    Models can only be created through their associated validator's create() methods.
    They inherit from IModel and have no read/write methods - serialization is
    handled by the validator.
    
    Note: This header only contains the model class definition and its private constructor.
    The validator implementations are in ValidatorName.hpp which includes this file.
    """
    class_name = defn.object_name
    validator_name = f"{class_name}Validator"
    deps = _collect_custom_type_dependencies(defn)
    enum_deps = _collect_enum_dependencies(defn)
    getters = _generate_getter_declarations(defn)
    members = _generate_field_members(defn)
    
    # Generate implementations for the inline section
    private_ctor_def = _generate_private_ctor(defn)
    getter_impls = _generate_getter_implementations(defn)

    out: List[str] = []
    out.append("// Auto-generated by model_validator_code_generator v{__version__} — DO NOT EDIT\n#pragma once\n\n")
    out.append("#include <boxpp/model/model.hpp>\n")
    out.append("#include <memory>\n")
    out.append("#include <optional>\n")
    out.append("#include <string>\n")
    out.append("#include <vector>\n")
    out.append("#include <cstdint>\n")
    out.append("#include <utility>\n")
    if any(_const_is_string(c) for c in defn.consts):
        out.append("#include <string_view>\n")
    if any(f.type == "integer_enum" for f in defn.fields):
        out.append("#include <type_traits>\n")
    for dep in deps:
        if dep == class_name:
            continue
        out.append(f"#include \"{dep}.hpp\"\n")
    for enum_dep in enum_deps:
        out.append(f"#include \"enums/{enum_dep}.hpp\"\n")
    
    # Add external type includes (e.g. <chrono>)
    for ext_inc in _collect_external_type_includes(defn):
        out.append(f"#include {ext_inc}\n")
    
    # Add using declarations for enum types
    if enum_deps:
        out.append("\n")
        for enum_dep in enum_deps:
            out.append(f"using {_GENERATED_NS}::{enum_dep};\n")

    out.append("\n")
    out.append(f"class {validator_name};\n\n")
    
    out.append(f"class {class_name} : public boxpp::IModel {{\n")
    out.append(f"    friend class {validator_name};\n")
    out.append("\n")
    out.append("public:\n")
    out.append(f"    using Ptr = std::shared_ptr<{class_name}>;\n")
    out.append(f"    using CPtr = std::shared_ptr<const {class_name}>;\n")
    out.append("\n")
    for c in defn.consts:
        cpp = _const_cpp_type(c)
        out.append(f"    /// `{c.field_name}: const {c.const_value}` in the spec — the same for every {class_name}.\n")
        out.append(f"    static constexpr {cpp} {_const_name(c)} = {_const_literal(c)};\n")
        out.append(f"    static constexpr {cpp} {c.field_name}() noexcept {{ return {_const_name(c)}; }}\n")
    if defn.consts:
        out.append("\n")
    out.append(getters)
    out.append("\n")
    out.append("private:\n")
    out.append(_generate_private_ctor_decl(defn))
    out.append("\n")
    out.append(members)
    out.append("};\n\n")
    out.append(private_ctor_def)
    out.append("\n")
    out.append(getter_impls)
    
    return "".join(out)


def _generate_private_ctor_decl(defn: SwaggerObjectDef) -> str:
    """Generate private constructor declaration."""
    class_name = defn.object_name
    seen = set()
    parts: List[str] = []
    # First add primitive fields
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if f.is_array or f.is_custom_type:
            continue
        member_type = _get_member_type(f)
        if parts:
            parts.append(", ")
        parts.append(f"{member_type} {f.field_name}")
    # Then add nested object fields (non-array custom types)
    seen_nested = set()
    for f in defn.fields:
        if f.field_name in seen_nested:
            continue
        seen_nested.add(f.field_name)
        if f.is_custom_type and not f.is_array:
            nested_type = f.type.replace("optional<", "").rstrip(">") if not f.is_required else f.type
            if parts:
                parts.append(", ")
            parts.append(f"std::shared_ptr<{nested_type}> {f.field_name}")
    # Then add array fields
    seen_arr = set()
    for f in defn.fields:
        if f.field_name in seen_arr:
            continue
        seen_arr.add(f.field_name)
        if not f.is_array:
            continue
        member_type = _get_member_type(f)
        if parts:
            parts.append(", ")
        parts.append(f"{member_type} {f.field_name}")
    if not parts:
        return f"    {class_name}() noexcept = default;\n"
    return f"    {class_name}(" + "".join(parts) + ") noexcept;\n"


def _generate_private_ctor(defn: SwaggerObjectDef) -> str:
    """Generate private constructor definition."""
    class_name = defn.object_name
    seen = set()
    params_parts: List[str] = []
    # First add primitive fields
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if f.is_array or f.is_custom_type:
            continue
        member_type = _get_member_type(f)
        if params_parts:
            params_parts.append(", ")
        params_parts.append(f"{member_type} {f.field_name}")
    # Then add nested object fields (non-array custom types)
    seen_nested = set()
    for f in defn.fields:
        if f.field_name in seen_nested:
            continue
        seen_nested.add(f.field_name)
        if f.is_custom_type and not f.is_array:
            nested_type = f.type.replace("optional<", "").rstrip(">") if not f.is_required else f.type
            if params_parts:
                params_parts.append(", ")
            params_parts.append(f"std::shared_ptr<{nested_type}> {f.field_name}")
    # Then add array fields
    seen_arr = set()
    for f in defn.fields:
        if f.field_name in seen_arr:
            continue
        seen_arr.add(f.field_name)
        if not f.is_array:
            continue
        member_type = _get_member_type(f)
        if params_parts:
            params_parts.append(", ")
        params_parts.append(f"{member_type} {f.field_name}")
    
    if not params_parts:
        return ""
    
    params = "".join(params_parts)
    lines = []
    lines.append(f"inline {class_name}::{class_name}({params}) noexcept\n")
    
    # Build member initializer list - primitives first
    initializers = []
    seen_init = set()
    for f in defn.fields:
        if f.field_name in seen_init:
            continue
        seen_init.add(f.field_name)
        if f.is_array or f.is_custom_type:
            continue
        member_name = f"{f.field_name}_"
        initializers.append(f"{member_name}(std::move({f.field_name}))")
    # Then nested objects
    seen_nested_init = set()
    for f in defn.fields:
        if f.field_name in seen_nested_init:
            continue
        seen_nested_init.add(f.field_name)
        if f.is_custom_type and not f.is_array:
            member_name = f"{f.field_name}_"
            initializers.append(f"{member_name}(std::move({f.field_name}))")
    # Then arrays
    seen_arr_init = set()
    for f in defn.fields:
        if f.field_name in seen_arr_init:
            continue
        seen_arr_init.add(f.field_name)
        if not f.is_array:
            continue
        member_name = f"{f.field_name}_"
        initializers.append(f"{member_name}(std::move({f.field_name}))")
    
    if initializers:
        lines.append("    : " + ", ".join(initializers) + " {\n")
    else:
        lines.append("{\n")
    lines.append("}\n\n")
    return "".join(lines)


def _generate_create_from_params_impl(defn: SwaggerObjectDef) -> str:
    model_name = defn.object_name
    validator_name = f"{model_name}Validator"

    seen: set = set()
    params_parts = []
    param_names = []
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if f.is_array or f.is_custom_type:
            continue
        member_type = _get_member_type(f)
        param_names.append(f.field_name)
        if params_parts:
            params_parts.append(", ")
        base = _get_base_field_type(f)
        if _is_scalar_type(base) and f.is_required:
            params_parts.append(f"{base} {f.field_name}")
        else:
            params_parts.append(f"const {member_type}& {f.field_name}")
    seen_nested: set = set()
    for f in defn.fields:
        if f.field_name in seen_nested:
            continue
        seen_nested.add(f.field_name)
        if f.is_custom_type and not f.is_array:
            nested_type = f.type.replace("optional<", "").rstrip(">") if not f.is_required else f.type
            param_names.append(f.field_name)
            if params_parts:
                params_parts.append(", ")
            params_parts.append(f"std::shared_ptr<{nested_type}> {f.field_name}")
    seen_arr: set = set()
    for f in defn.fields:
        if f.field_name in seen_arr:
            continue
        seen_arr.add(f.field_name)
        if not f.is_array:
            continue
        member_type = _get_member_type(f)
        param_names.append(f.field_name)
        if params_parts:
            params_parts.append(", ")
        params_parts.append(f"const {member_type}& {f.field_name}")

    params = "".join(params_parts) if params_parts else ""

    lines = []
    lines.append(f"inline {validator_name}::CreateResult {validator_name}::createFromMemory({params}) {{\n")
    lines.append("    boxpp::ErrorList errors;\n\n")

    seen2: set = set()
    for f in defn.fields:
        if f.field_name in seen2:
            continue
        seen2.add(f.field_name)
        if f.is_array:
            # Emit minLength / maxLength size checks for in-memory arrays.
            has_min = f.min_length is not None
            has_max = f.max_length is not None
            if has_min or has_max:
                if f.is_required:
                    if has_min:
                        lines.append(f"    if ({f.field_name}.size() < {f.min_length}u) {{\n")
                        lines.append(f"        errors.add(\"[{f.field_name}] Field '{f.field_name}' length \" + std::to_string({f.field_name}.size()) + \" is less than minimum required length {f.min_length}\");\n")
                        lines.append("    }\n")
                    if has_max:
                        lines.append(f"    if ({f.field_name}.size() > {f.max_length}u) {{\n")
                        lines.append(f"        errors.add(\"[{f.field_name}] Field '{f.field_name}' length \" + std::to_string({f.field_name}.size()) + \" exceeds maximum allowed length {f.max_length}\");\n")
                        lines.append("    }\n")
                else:
                    if has_min or has_max:
                        lines.append(f"    if ({f.field_name}.has_value()) {{\n")
                        if has_min:
                            lines.append(f"        if ({f.field_name}.value().size() < {f.min_length}u) {{\n")
                            lines.append(f"            errors.add(\"[{f.field_name}] Field '{f.field_name}' length \" + std::to_string({f.field_name}.value().size()) + \" is less than minimum required length {f.min_length}\");\n")
                            lines.append("        }\n")
                        if has_max:
                            lines.append(f"        if ({f.field_name}.value().size() > {f.max_length}u) {{\n")
                            lines.append(f"            errors.add(\"[{f.field_name}] Field '{f.field_name}' length \" + std::to_string({f.field_name}.value().size()) + \" exceeds maximum allowed length {f.max_length}\");\n")
                            lines.append("        }\n")
                        lines.append("    }\n")
            if f.strong_type:
                # Every element must be a valid value of its strong type.
                container = f.field_name if f.is_required else f"{f.field_name}.value()"
                guard = "" if f.is_required else f"    if ({f.field_name}.has_value())\n"
                lines.append(guard)
                lines.append(f"    for (std::size_t i = 0; i < {container}.size(); ++i) {{\n")
                lines.append(f"        if (auto r = {f.strong_type}::create({container}[i].value()); r.error) {{\n")
                lines.append(f"            errors.add(\"[{f.field_name}][\" + std::to_string(i) + \"] \" + r.error.value());\n")
                lines.append("        }\n")
                lines.append("    }\n")
            continue
        if f.is_custom_type:
            continue
        if f.is_external_type:
            # Derived/external types: check the wire value against the type's
            # constraints narrowed by the field's own.
            if f.is_nullable or not (f.min_value is not None or f.max_value is not None or f.min_length is not None
                                     or f.max_length is not None or f.pattern or f.strong_type):
                continue
            ext = f.external_type_info
            validator_var = f"{f.field_name}Validator_"
            if f.is_required:
                wire = ext.unwrap.replace("{value}", f.field_name)
                lines.append(f"    if (auto err = {validator_var}.validateValue({wire})) {{\n")
                lines.append(f"        errors.add(\"[{f.field_name}] \" + err.value());\n")
                lines.append("    }\n")
            else:
                wire = ext.unwrap.replace("{value}", f"{f.field_name}.value()")
                lines.append(f"    if ({f.field_name}.has_value()) {{\n")
                lines.append(f"        if (auto err = {validator_var}.validateValue({wire})) {{\n")
                lines.append(f"            errors.add(\"[{f.field_name}] \" + err.value());\n")
                lines.append("        }\n")
                lines.append("    }\n")
            continue

        validator_name_var = f"{f.field_name}Validator_"

        if f.type == "string_enum":
            if not f.is_required:
                lines.append(f"    if ({f.field_name}.has_value()) {{\n")
                lines.append(f"        if (auto sv = {_GENERATED_NS}::toString({f.field_name}.value())) {{\n")
                lines.append(f"            if (auto err = {validator_name_var}.validateValue(std::string(sv.value()))) {{\n")
                lines.append(f"                errors.add(\"[{f.field_name}] \" + err.value());\n")
                lines.append("            }\n")
                lines.append("        }\n")
                lines.append("    }\n")
            else:
                lines.append(f"    if (auto sv = {_GENERATED_NS}::toString({f.field_name})) {{\n")
                lines.append(f"        if (auto err = {validator_name_var}.validateValue(std::string(sv.value()))) {{\n")
                lines.append(f"            errors.add(\"[{f.field_name}] \" + err.value());\n")
                lines.append("        }\n")
                lines.append("    }\n")
        elif not f.is_required:
            lines.append(f"    if ({f.field_name}.has_value()) {{\n")
            lines.append(f"        if (auto err = {validator_name_var}.validateValue({f.field_name}.value())) {{\n")
            lines.append(f"            errors.add(\"[{f.field_name}] \" + err.value());\n")
            lines.append("        }\n")
            lines.append("    }\n")
        else:
            lines.append(f"    if (auto err = {validator_name_var}.validateValue({f.field_name})) {{\n")
            lines.append(f"        errors.add(\"[{f.field_name}] \" + err.value());\n")
            lines.append("    }\n")

    lines.append("\n")
    lines.append("    if (!errors.empty()) {\n")
    lines.append("        return {nullptr, errors.str()};\n")
    lines.append("    }\n\n")

    if param_names:
        lines.append(f"    return {{std::shared_ptr<{model_name}>(new {model_name}({', '.join(param_names)}))}};\n")
    else:
        lines.append(f"    return {{std::shared_ptr<{model_name}>(new {model_name}())}};\n")
    lines.append("}\n\n")
    return "".join(lines)


def _generate_create_from_reader_impl(defn: SwaggerObjectDef) -> str:
    model_name = defn.object_name
    validator_name = f"{model_name}Validator"

    lines = []
    lines.append(f"inline {validator_name}::CreateResult {validator_name}::createFromReader(boxpp::IDataReader& reader) {{\n")
    lines.append("    boxpp::ErrorList errors;\n\n")
    for c in defn.consts:
        camel = _to_camel_case(c.field_name)
        cpp = _get_primitive_type_name(c.type)
        lines.append(f"    // {c.field_name} is const {c.const_value}: it may be left out; when given it must be {c.const_value}\n")
        lines.append(f"    std::optional<{cpp}> {camel};\n")
        lines.append(f"    if (auto readErr = {_build_reader_call(c, camel, 'reader')}; readErr.has_value()) {{\n")
        lines.append(f"        errors.add(readErr.value());\n")
        lines.append(f"    }} else if ({camel}.has_value() && *{camel} != {model_name}::{_const_name(c)}) {{\n")
        lines.append(f"        errors.add(\"[{c.field_name}] must be {c.const_value}\");\n")
        lines.append(f"    }}\n\n")

    seen: set = set()
    primitive_vars = []
    nested_vars = []
    array_vars = []

    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)

        camel = _to_camel_case(f.field_name)

        # ── Arrays ────────────────────────────────────────────────────────
        if f.is_array:
            array_vars.append(camel)
            elem_type = _get_array_element_type(f)
            member_type = _get_member_type(f)
            if f.is_custom_type:
                elem_validator = f"{f.element_type or f.type}Validator"
                if f.is_required:
                    lines.append(f"    std::vector<{elem_type}> {camel};\n")
                    lines.append(f"    {{\n")
                    lines.append(f"        size_t arrSize = 0;\n")
                    lines.append(f"        if (auto sizeErr = reader.getArrayFieldSize(\"{f.field_name}\", arrSize); sizeErr.has_value()) {{\n")
                    lines.append(f"            errors.add(sizeErr.value());\n")
                    lines.append(f"        }} else {{\n")
                    lines.append(f"            for (size_t i = 0; i < arrSize; ++i) {{\n")
                    lines.append(f"                auto elemReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                    lines.append(f"                if (!elemReader) continue;\n")
                    lines.append(f"                auto [item, itemErr] = {elem_validator}::template create<boxpp::IDataReader>(*elemReader);\n")
                    lines.append(f"                if (itemErr.has_value()) return {{nullptr, itemErr.value()}};\n")
                    lines.append(f"                if (item) {camel}.push_back(*item);\n")
                    lines.append(f"            }}\n")
                    lines.append(f"        }}\n")
                    lines.append(f"    }}\n")
                else:
                    lines.append(f"    {member_type} {camel};\n")
                    lines.append(f"    {{\n")
                    lines.append(f"        size_t arrSize = 0;\n")
                    lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arrSize);\n")
                    lines.append(f"        if (arrSize > 0) {{\n")
                    lines.append(f"            {camel}.emplace();\n")
                    lines.append(f"            for (size_t i = 0; i < arrSize; ++i) {{\n")
                    lines.append(f"                auto elemReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                    lines.append(f"                if (!elemReader) continue;\n")
                    lines.append(f"                auto [item, itemErr] = {elem_validator}::template create<boxpp::IDataReader>(*elemReader);\n")
                    lines.append(f"                if (itemErr.has_value()) return {{nullptr, itemErr.value()}};\n")
                    lines.append(f"                if (item) {camel}->push_back(*item);\n")
                    lines.append(f"            }}\n")
                    lines.append(f"        }}\n")
                    lines.append(f"    }}\n")
            else:
                if f.is_external_type and f.external_type_info:
                    ext = f.external_type_info
                    gen_type = ext.gen_type
                    transport_primitive = _get_primitive_type_name(ext.transport_type)
                    reader_method = _get_reader_method_for_cpp_type(transport_primitive)
                    if f.is_required:
                        lines.append(f"    std::vector<{gen_type}> {camel};\n")
                        lines.append(f"    {{\n")
                        lines.append(f"        size_t arrSize = 0;\n")
                        lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arrSize);\n")
                        lines.append(f"        for (size_t i = 0; i < arrSize; ++i) {{\n")
                        lines.append(f"            auto elemReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                        lines.append(f"            if (!elemReader) continue;\n")
                        lines.append(f"            std::optional<{transport_primitive}> rawVal;\n")
                        lines.append(f"            elemReader->{reader_method}(\"value\", rawVal);\n")
                        wrap_expr = ext.wrap.replace("{value}", "rawVal.value()")
                        lines.append(f"            if (rawVal.has_value()) {camel}.push_back({wrap_expr});\n")
                        lines.append(f"        }}\n")
                        lines.append(f"    }}\n")
                    else:
                        lines.append(f"    {member_type} {camel};\n")
                        lines.append(f"    {{\n")
                        lines.append(f"        size_t arrSize = 0;\n")
                        lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arrSize);\n")
                        lines.append(f"        if (arrSize > 0) {{\n")
                        lines.append(f"            {camel}.emplace();\n")
                        lines.append(f"            for (size_t i = 0; i < arrSize; ++i) {{\n")
                        lines.append(f"                auto elemReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                        lines.append(f"                if (!elemReader) continue;\n")
                        lines.append(f"                std::optional<{transport_primitive}> rawVal;\n")
                        lines.append(f"                elemReader->{reader_method}(\"value\", rawVal);\n")
                        wrap_expr = ext.wrap.replace("{value}", "rawVal.value()")
                        lines.append(f"                if (rawVal.has_value()) {camel}->push_back({wrap_expr});\n")
                        lines.append(f"            }}\n")
                        lines.append(f"        }}\n")
                        lines.append(f"    }}\n")
                else:
                    reader_method = _get_reader_method_for_cpp_type(elem_type)
                    if f.is_required:
                        lines.append(f"    std::vector<{elem_type}> {camel};\n")
                        lines.append(f"    {{\n")
                        lines.append(f"        size_t arrSize = 0;\n")
                        lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arrSize);\n")
                        lines.append(f"        for (size_t i = 0; i < arrSize; ++i) {{\n")
                        lines.append(f"            auto elemReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                        lines.append(f"            if (!elemReader) continue;\n")
                        lines.append(f"            std::optional<{elem_type}> elemVal;\n")
                        lines.append(f"            elemReader->{reader_method}(\"value\", elemVal);\n")
                        lines.append(f"            if (elemVal.has_value()) {camel}.push_back(elemVal.value());\n")
                        lines.append(f"        }}\n")
                        lines.append(f"    }}\n")
                    else:
                        lines.append(f"    {member_type} {camel};\n")
                        lines.append(f"    {{\n")
                        lines.append(f"        size_t arrSize = 0;\n")
                        lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arrSize);\n")
                        lines.append(f"        if (arrSize > 0) {{\n")
                        lines.append(f"            {camel}.emplace();\n")
                        lines.append(f"            for (size_t i = 0; i < arrSize; ++i) {{\n")
                        lines.append(f"                auto elemReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                        lines.append(f"                if (!elemReader) continue;\n")
                        lines.append(f"                std::optional<{elem_type}> elemVal;\n")
                        lines.append(f"                elemReader->{reader_method}(\"value\", elemVal);\n")
                        lines.append(f"                if (elemVal.has_value()) {camel}->push_back(elemVal.value());\n")
                        lines.append(f"            }}\n")
                        lines.append(f"        }}\n")
                        lines.append(f"    }}\n")
            continue

        # ── Nested object ──────────────────────────────────────────────────
        if f.is_custom_type:
            nested_type = f.type
            nested_validator = f"{nested_type}Validator"
            nested_vars.append(camel)
            lines.append(f"    std::shared_ptr<{nested_type}> {camel};\n")
            lines.append(f"    if (auto nestedReader = reader.getNestedObjectField(\"{f.field_name}\")) {{\n")
            lines.append(f"        auto [nestedObj, nestedErr] = {nested_validator}::template create<boxpp::IDataReader>(*nestedReader);\n")
            lines.append(f"        if (nestedObj) {{\n")
            lines.append(f"            {camel} = std::const_pointer_cast<{nested_type}>(nestedObj);\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (nestedErr.has_value()) {{\n")
            lines.append(f"            errors.add(nestedErr.value());\n")
            lines.append(f"        }}\n")
            lines.append(f"    }}\n")
            continue

        # ── Primitive / enum / external ────────────────────────────────────
        member_type = _get_member_type(f)
        primitive_vars.append(camel)

        if f.type in {"integer_enum", "string_enum"} and f.enum_ref:
            enum_type = f"{_GENERATED_NS}::{f.enum_ref}"
            camel_raw = f"{camel}Raw"
            if f.type == "integer_enum":
                lines.append(f"    std::optional<int64_t> {camel_raw};\n")
                read_expr = f"reader.getInt64Field(\"{f.field_name}\", {camel_raw})"
            else:
                lines.append(f"    std::optional<std::string> {camel_raw};\n")
                read_expr = f"reader.getStringField(\"{f.field_name}\", {camel_raw})"

            if not f.is_required:
                lines.append(f"    if (auto readErr = {read_expr}; readErr.has_value()) {{\n")
                lines.append(f"        errors.add(readErr.value());\n")
                lines.append(f"    }}\n")
                lines.append(f"    {member_type} {camel} = std::nullopt;\n")
                lines.append(f"    if ({camel_raw}.has_value()) {{\n")
                if f.type == "integer_enum":
                    lines.append(f"        {camel} = {_GENERATED_NS}::fromInt<{enum_type}>(static_cast<std::underlying_type_t<{enum_type}>>({camel_raw}.value()));\n")
                else:
                    lines.append(f"        {camel} = {_GENERATED_NS}::fromString<{enum_type}>({camel_raw}.value());\n")
                lines.append(f"    }}\n")
            else:
                if f.is_nullable:
                    lines.append(f"    if (!reader.isNullField(\"{f.field_name}\").has_value()) {{\n")
                    lines.append(f"        // field is null -- {camel_raw} stays nullopt, that is valid\n")
                    lines.append(f"    }} else if (auto readErr = {read_expr}; readErr.has_value()) {{\n")
                    lines.append(f"        errors.add(readErr.value());\n")
                    lines.append(f"    }} else if (!{camel_raw}.has_value()) {{\n")
                    lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
                    lines.append(f"    }}\n")
                else:
                    lines.append(f"    if (auto readErr = {read_expr}; readErr.has_value()) {{\n")
                    lines.append(f"        errors.add(readErr.value());\n")
                    lines.append(f"    }} else if (!{camel_raw}.has_value()) {{\n")
                    lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
                    lines.append(f"    }}\n")
                lines.append(f"    {member_type} {camel}{{}};\n")
                lines.append(f"    if ({camel_raw}.has_value()) {{\n")
                if f.type == "integer_enum":
                    lines.append(f"        if (auto v = {_GENERATED_NS}::fromInt<{enum_type}>(static_cast<std::underlying_type_t<{enum_type}>>({camel_raw}.value()))) {{\n")
                else:
                    lines.append(f"        if (auto v = {_GENERATED_NS}::fromString<{enum_type}>({camel_raw}.value())) {{\n")
                lines.append(f"            {camel} = v.value();\n")
                lines.append(f"        }}\n")
                lines.append(f"    }}\n")

        else:
            primitive = _get_primitive_type_name(f.type)
            if f.is_external_type and f.external_type_info:
                ext = f.external_type_info
                gen_type = ext.gen_type
                camel_opt = f"{camel}Opt"
                read_expr = _build_reader_call(f, camel_opt, 'reader')
                lines.append(f"    std::optional<{primitive}> {camel_opt};\n")
                lines.append(f"    if (auto readErr = {read_expr}; readErr.has_value()) {{\n")
                lines.append(f"        errors.add(readErr.value());\n")
                if not f.is_required:
                    lines.append(f"    }}\n")
                    lines.append(f"    std::optional<{gen_type}> {camel};\n")
                    lines.append(f"    if ({camel_opt}.has_value()) {{\n")
                    wrap_expr = ext.wrap.replace("{value}", f"{camel_opt}.value()")
                    lines.append(f"        {camel} = {wrap_expr};\n")
                    lines.append(f"    }}\n")
                else:
                    if f.is_nullable:
                        lines.append(f"    }} else if (!reader.isNullField(\"{f.field_name}\").has_value()) {{\n")
                        lines.append(f"        // field is null -- {camel_opt} stays nullopt, that is valid\n")
                        lines.append(f"    }} else if (!{camel_opt}.has_value()) {{\n")
                        lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
                        lines.append(f"    }}\n")
                    else:
                        lines.append(f"    }} else if (!{camel_opt}.has_value()) {{\n")
                        lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
                        lines.append(f"    }}\n")
                    wrap_expr = ext.wrap.replace("{value}", f"{camel_opt}.value_or({primitive}{{}})")
                    lines.append(f"    {gen_type} {camel} = {wrap_expr};\n")

            elif not f.is_required:
                if f.is_nullable:
                    lines.append(f"    {member_type} {camel};\n")
                    lines.append(f"    if (!reader.isNullField(\"{f.field_name}\").has_value()) {{\n")
                    lines.append(f"        // field is null -- {camel} stays nullopt\n")
                    lines.append(f"    }} else if (auto readErr = {_build_reader_call(f, camel, 'reader')}; readErr.has_value()) {{\n")
                    lines.append(f"        errors.add(readErr.value());\n")
                    lines.append(f"    }}\n")
                else:
                    lines.append(f"    {member_type} {camel};\n")
                    lines.append(f"    if (auto readErr = {_build_reader_call(f, camel, 'reader')}; readErr.has_value()) {{\n")
                    lines.append(f"        errors.add(readErr.value());\n")
                    lines.append(f"    }}\n")
            else:
                camel_opt = f"{camel}Opt"
                read_expr = _build_reader_call(f, camel_opt, 'reader')
                lines.append(f"    std::optional<{primitive}> {camel_opt};\n")
                if f.is_nullable:
                    lines.append(f"    if (!reader.isNullField(\"{f.field_name}\").has_value()) {{\n")
                    lines.append(f"        // field is null -- {camel_opt} stays nullopt, that is valid\n")
                    lines.append(f"    }} else if (auto readErr = {read_expr}; readErr.has_value()) {{\n")
                    lines.append(f"        errors.add(readErr.value());\n")
                    lines.append(f"    }} else if (!{camel_opt}.has_value()) {{\n")
                    lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
                    lines.append(f"    }}\n")
                else:
                    lines.append(f"    if (auto readErr = {read_expr}; readErr.has_value()) {{\n")
                    lines.append(f"        errors.add(readErr.value());\n")
                    lines.append(f"    }} else if (!{camel_opt}.has_value()) {{\n")
                    lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
                    lines.append(f"    }}\n")
                lines.append(f"    {primitive} {camel} = {camel_opt}.value_or({primitive}{{}});\n")

        lines.append("\n")

    all_vars = primitive_vars + nested_vars + array_vars
    if all_vars:
        lines.append(f"    auto [model, memErr] = createFromMemory({', '.join(f'std::move({v})' for v in all_vars)});\n")
    else:
        lines.append(f"    auto [model, memErr] = createFromMemory();\n")
    lines.append("    if (memErr.has_value()) {\n")
    lines.append("        errors.add(memErr.value());\n")
    lines.append("    }\n")
    lines.append("    if (!errors.empty()) {\n")
    lines.append("        return {nullptr, errors.str()};\n")
    lines.append("    }\n")
    lines.append("    return {model, std::nullopt};\n")
    lines.append("}\n\n")
    return "".join(lines)


def _generate_write_impl(defn: SwaggerObjectDef) -> str:
    model_name = defn.object_name
    validator_name = f"{model_name}Validator"

    has_writable_fields = bool(defn.fields) or bool(defn.consts)

    lines = []
    if defn.fields:
        lines.append(f"inline boxpp::WriteResult<> {validator_name}::writeImpl(const {model_name}& model, boxpp::IDataWriter& writer) const {{\n")
    elif defn.consts:
        lines.append(f"inline boxpp::WriteResult<> {validator_name}::writeImpl([[maybe_unused]] const {model_name}& model, boxpp::IDataWriter& writer) const {{\n")
    else:
        lines.append(f"inline boxpp::WriteResult<> {validator_name}::writeImpl([[maybe_unused]] const {model_name}& model, [[maybe_unused]] boxpp::IDataWriter& writer) const {{\n")

    if has_writable_fields:
        lines.append("    boxpp::ErrorList errors;\n\n")

    for c in defn.consts:
        value = f"std::string({model_name}::{_const_name(c)})" if _const_is_string(c) else f"{model_name}::{_const_name(c)}"
        lines.append(f"    if (auto err = {_build_writer_call(c, value)}) {{\n")
        lines.append(f"        errors.add(err.value());\n")
        lines.append("    }\n")

    seen: set = set()
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if f.is_array or f.is_custom_type:
            continue
        getter = f"model.{f.field_name}()"
        if not f.is_required:
            lines.append(f"    if ({getter}.has_value()) {{\n")
            lines.append(f"        if (auto err = {_build_writer_call(f, getter + '.value()')}) {{\n")
            lines.append(f"            errors.add(err.value());\n")
            lines.append("        }\n")
            lines.append("    }\n")
        else:
            lines.append(f"    if (auto err = {_build_writer_call(f, getter)}) {{\n")
            lines.append(f"        errors.add(err.value());\n")
            lines.append("    }\n")

    seen_arr: set = set()
    for f in defn.fields:
        if f.field_name in seen_arr:
            continue
        seen_arr.add(f.field_name)
        if not (f.is_array and f.is_custom_type):
            continue
        elem_type = f.element_type or f.type
        elem_validator = f"{elem_type}Validator"
        fld = f.field_name
        if f.is_required:
            lines.append(f"    {{\n")
            lines.append(f"        nlohmann::json arr = nlohmann::json::array();\n")
            lines.append(f"        for (const auto& elem : model.{fld}()) {{\n")
            lines.append(f"            auto elemResult = {elem_validator}::write<nlohmann::json>(elem, \"application/json\");\n")
            lines.append(f"            if (elemResult.error.has_value()) return {{ elemResult.error.value() }};\n")
            lines.append(f"            arr.push_back(std::move(*elemResult.data));\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (auto err = writer.setRawJsonField(\"{fld}\", arr.dump())) {{\n")
            lines.append(f"            errors.add(err.value());\n")
            lines.append(f"        }}\n")
            lines.append(f"    }}\n")
        else:
            lines.append(f"    if (model.{fld}().has_value()) {{\n")
            lines.append(f"        nlohmann::json arr = nlohmann::json::array();\n")
            lines.append(f"        for (const auto& elem : model.{fld}().value()) {{\n")
            lines.append(f"            auto elemResult = {elem_validator}::write<nlohmann::json>(elem, \"application/json\");\n")
            lines.append(f"            if (elemResult.error.has_value()) return {{ elemResult.error.value() }};\n")
            lines.append(f"            arr.push_back(std::move(*elemResult.data));\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (auto err = writer.setRawJsonField(\"{fld}\", arr.dump())) {{\n")
            lines.append(f"            errors.add(err.value());\n")
            lines.append(f"        }}\n")
            lines.append(f"    }}\n")

    seen_prim_arr: set = set()
    for f in defn.fields:
        if f.field_name in seen_prim_arr:
            continue
        seen_prim_arr.add(f.field_name)
        if not f.is_array or f.is_custom_type:
            continue
        fld = f.field_name
        # Derived/external element types travel as their wire value.
        elem_expr = (f.external_type_info.unwrap.replace("{value}", "elem")
                     if f.is_external_type and f.external_type_info else "elem")
        if f.is_required:
            lines.append(f"    {{\n")
            lines.append(f"        nlohmann::json arr = nlohmann::json::array();\n")
            lines.append(f"        for (const auto& elem : model.{fld}()) {{\n")
            lines.append(f"            arr.push_back({elem_expr});\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (auto err = writer.setRawJsonField(\"{fld}\", arr.dump())) {{\n")
            lines.append(f"            errors.add(err.value());\n")
            lines.append(f"        }}\n")
            lines.append(f"    }}\n")
        else:
            lines.append(f"    if (model.{fld}().has_value()) {{\n")
            lines.append(f"        nlohmann::json arr = nlohmann::json::array();\n")
            lines.append(f"        for (const auto& elem : model.{fld}().value()) {{\n")
            lines.append(f"            arr.push_back({elem_expr});\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (auto err = writer.setRawJsonField(\"{fld}\", arr.dump())) {{\n")
            lines.append(f"            errors.add(err.value());\n")
            lines.append(f"        }}\n")
            lines.append(f"    }}\n")

    seen_obj: set = set()
    for f in defn.fields:
        if f.field_name in seen_obj:
            continue
        seen_obj.add(f.field_name)
        if f.is_array or not f.is_custom_type:
            continue
        obj_type = f.type
        obj_validator = f"{obj_type}Validator"
        fld = f.field_name
        if f.is_required:
            lines.append(f"    if (model.{fld}()) {{\n")
            lines.append(f"        auto nestedResult = {obj_validator}::write<nlohmann::json>(*model.{fld}(), \"application/json\");\n")
            lines.append(f"        if (nestedResult.error.has_value()) return {{ nestedResult.error.value() }};\n")
            lines.append(f"        if (auto err = writer.setRawJsonField(\"{fld}\", nestedResult.data->dump())) {{\n")
            lines.append(f"            errors.add(err.value());\n")
            lines.append(f"        }}\n")
            lines.append(f"    }}\n")
        else:
            # Optional nested object: a null CPtr encodes "absent" (same accessor
            # API as the required case), so test the pointer directly.
            lines.append(f"    if (model.{fld}()) {{\n")
            lines.append(f"        auto nestedResult = {obj_validator}::write<nlohmann::json>(*model.{fld}(), \"application/json\");\n")
            lines.append(f"        if (nestedResult.error.has_value()) return {{ nestedResult.error.value() }};\n")
            lines.append(f"        if (auto err = writer.setRawJsonField(\"{fld}\", nestedResult.data->dump())) {{\n")
            lines.append(f"            errors.add(err.value());\n")
            lines.append(f"        }}\n")
            lines.append(f"    }}\n")

    lines.append("\n")
    if has_writable_fields:
        lines.append("    if (!errors.empty()) {\n")
        lines.append("        return { errors.str() };\n")
        lines.append("    }\n")
    lines.append("    return {};\n")
    lines.append("}\n")
    return "".join(lines)


def _get_schema_type(text: str) -> str:
    """Extract the root-level 'type:' value from a YAML schema.
    
    Returns the type string (e.g. 'object', 'integer_enum', 'string_enum', 'uuid'),
    or empty string if no type: field is found at root level.
    """
    for line in text.splitlines():
        stripped = line.strip()
        if stripped.startswith("type:") and not line[0].isspace():
            return stripped[5:].strip()
    return ""


def _is_enum_schema(text: str) -> bool:
    """Check if the YAML text defines an enum type (has type: string_enum or type: integer_enum)."""
    schema_type = _get_schema_type(text)
    return schema_type in {"integer_enum", "string_enum"}


def _is_object_schema(text: str) -> bool:
    """Check if the YAML text defines an object model (has type: object)."""
    return _get_schema_type(text) == "object"


def _parse_enum_schema(text: str) -> Tuple[str, str, str, List[Tuple[str, int]]]:
    """Parse an enum YAML schema.
    
    Returns:
        (name, description, enum_kind, values)
        where enum_kind is 'string_enum' or 'integer_enum'
        and values is list of (name, int_value) tuples
    """
    name = ""
    description = ""
    enum_kind = ""
    values: List[Tuple[str, int]] = []
    
    lines = text.splitlines()
    i = 0
    while i < len(lines):
        line = lines[i]
        stripped = line.strip()
        
        if stripped.startswith("name:"):
            name = stripped.split(":", 1)[1].strip()
        elif stripped.startswith("description:"):
            description = stripped.split(":", 1)[1].strip()
        elif stripped == "type: string_enum":
            enum_kind = "string_enum"
        elif stripped == "type: integer_enum":
            enum_kind = "integer_enum"
        elif stripped.startswith("values:"):
            # Parse enum values from the values: list
            j = i + 1
            val_idx = 0
            while j < len(lines):
                val_line = lines[j].strip()
                if not val_line or val_line.startswith("#"):
                    j += 1
                    continue
                if not val_line.startswith("-"):
                    break
                # Extract value: "- Name: 1" -> ("Name", 1) or "- Name" -> ("Name", val_idx)
                content = val_line[1:].strip()
                if ":" in content:
                    parts = content.split(":", 1)
                    val_name = parts[0].strip()
                    val_int = int(parts[1].strip())
                else:
                    val_name = content
                    val_int = val_idx
                values.append((val_name, val_int))
                val_idx += 1
                j += 1
            i = j
            continue
        i += 1
    
    return name, description, enum_kind, values


def _generate_enum_header(name: str, description: str, enum_kind: str, values: List[Tuple[str, int]]) -> str:
    """Generate a C++ enum header file."""
    out: List[str] = []
    out.append("// Auto-generated by model_validator_code_generator v{__version__} — DO NOT EDIT\n#pragma once\n\n")
    out.append("#include <string>\n")
    out.append("#include <string_view>\n")
    out.append("#include <cstdint>\n")
    out.append("#include <optional>\n")
    out.append("#include <type_traits>\n\n")
    out.append(f"namespace {_GENERATED_NS} {{\n\n")
    
    # Generate description comment
    if description:
        out.append(f"/**\n * @brief {description}\n */\n")
    
    # Determine underlying type
    underlying = "uint8_t"
    if values:
        max_val = max(v[1] for v in values)
        if max_val > 255:
            underlying = "uint16_t"
        if max_val > 65535:
            underlying = "uint32_t"
    
    out.append(f"enum class {name} : {underlying} {{\n")
    for val_name, val_int in values:
        out.append(f"  {val_name} = {val_int},\n")
    out.append(f"}};\n\n")
    
    out.append(f"inline std::optional<std::string_view> toString({name} value) {{\n")
    out.append("  switch (value) {\n")
    for val_name, _ in values:
        out.append(f"    case {name}::{val_name}: return \"{val_name}\";\n")
    out.append("    default: return std::nullopt;\n")
    out.append("  }\n")
    out.append("}\n\n")
    
    out.append("template<typename T>\n")
    out.append("std::optional<T> fromString(std::string_view str);\n\n")
    out.append("template<>\n")
    out.append(f"inline std::optional<{name}> fromString<{name}>(std::string_view str) {{\n")
    for val_name, _ in values:
        out.append(f"  if (str == \"{val_name}\") return {name}::{val_name};\n")
    out.append("  return std::nullopt;\n")
    out.append("}\n\n")
    
    out.append("template<typename T>\n")
    out.append("std::optional<T> fromInt(std::underlying_type_t<T> value);\n\n")
    out.append("template<>\n")
    out.append(f"inline std::optional<{name}> fromInt<{name}>(std::underlying_type_t<{name}> value) {{\n")
    out.append("  switch (value) {\n")
    for val_name, val_int in values:
        out.append(f"    case {val_int}: return {name}::{val_name};\n")
    out.append("    default: return std::nullopt;\n")
    out.append("  }\n")
    out.append("}\n\n")
    
    out.append(f"}}\n")
    out.append(_library_from_int_hook(name))
    
    return "".join(out)


import subprocess


def _run_clang_format(file_path: str) -> None:
    """Run clang-format on a generated file if available."""
    try:
        subprocess.run(
            ["clang-format", "-i", file_path],
            check=True,
            capture_output=True,
        )
    except FileNotFoundError:
        pass  # clang-format not installed, skip formatting
    except subprocess.CalledProcessError:
        pass  # clang-format failed, skip formatting


def _generate_from_file(schema_path: str, out_dir: str) -> None:
    with open(schema_path, "r", encoding="utf-8") as f:
        text = f.read()

    print(f"Parsing schema definition from: {schema_path}")

    # A derived model (`type: <ParentModel>`) is generated from its flattened
    # spec: every inherited field plus its own (see tools/boxpp_models.py).
    global _derivation_parent, _derivation_parent_def
    _derivation_parent, _derivation_parent_def = None, None
    try:
        import yaml as _yaml
        _data = _yaml.safe_load(text)
    except Exception:
        _data = None
    if isinstance(_data, dict) and is_derived_model(_data, _type_registry):
        try:
            flat = flatten_model(schema_path, _type_registry)
            parent_flat = flatten_model(flat.parent_path, _type_registry)
        except TypeSpecError as exc:
            print(f"ERROR: {exc}", file=sys.stderr)
            sys.exit(1)
        print(f"Derived model: {' -> '.join(flat.chain)}")
        text = render_yaml(flat.data)
        parent_schema = _parse_yaml_schema(render_yaml(parent_flat.data))
        parent_type = parent_schema.type_definitions[0]
        parent_def = SwaggerObjectDef(object_name=parent_type.type_name, description=parent_type.description,
                                      type_definitions=parent_schema.type_definitions, fields=list(parent_type.fields))
        for f in parent_def.fields:
            _resolve_field_refs(f, str(flat.parent_path))
        _split_consts(parent_def)
        _derivation_parent, _derivation_parent_def = flat.parent, parent_def
    elif isinstance(_data, dict) and _data.get("type") == "object":
        try:
            flatten_model(schema_path, _type_registry)  # the model rules (`unique:`, `const:`, …)
        except TypeSpecError as exc:
            print(f"ERROR: {exc}", file=sys.stderr)
            sys.exit(1)
    
    # Determine schema type from root-level 'type:' field
    schema_type = _get_schema_type(text)
    if not schema_type:
        print(f"ERROR: {schema_path} is missing a root-level 'type:' field.\n"
              f"  Every spec must declare its type (e.g. 'type: object', "
              f"'type: integer_enum', 'type: string_enum').", file=sys.stderr)
        sys.exit(1)

    # Check if this is an enum schema
    if _is_enum_schema(text):
        name, description, enum_kind, values = _parse_enum_schema(text)
        print(f"Enum type found: {name} ({enum_kind}, {len(values)} values)")
        
        os.makedirs(out_dir, exist_ok=True)
        
        enum_content = _generate_enum_header(name, description, enum_kind, values)
        enum_path = os.path.join(out_dir, f"{name}.hpp")
        with open(enum_path, "w", encoding="utf-8") as ef:
            ef.write(enum_content)
        _run_clang_format(enum_path)
        print(f"  ✓ Generated enum: {enum_path}")
        print("\nGeneration completed successfully!")
        return

    if not _is_object_schema(text):
        print(f"Skipping {schema_path}: type is '{schema_type}', not 'object'. No model generated.")
        return
    
    schema = _parse_yaml_schema(text)
    print(f"Types found: {len(schema.type_definitions)}")

    os.makedirs(out_dir, exist_ok=True)

    for type_def in schema.type_definitions:
        print(
            f"\nGenerating validator for type: {type_def.type_name} ({len(type_def.fields)} fields)"
        )
        # Build a SwaggerObjectDef view for this type
        obj = SwaggerObjectDef(
            object_name=type_def.type_name,
            description=type_def.description,
            type_definitions=schema.type_definitions,
            fields=list(type_def.fields),
        )
        # Resolve field references (enums, nested objects)
        for f in obj.fields:
            _resolve_field_refs(f, schema_path)
        _split_consts(obj)

        header_content = _generate_header(obj)
        header_path = os.path.join(out_dir, f"{type_def.type_name}Validator.hpp")
        with open(header_path, "w", encoding="utf-8") as hf:
            hf.write(header_content)
        _run_clang_format(header_path)
        print(f"  ✓ Generated header: {header_path}")

        # For compatibility, emit an empty .cpp implementation file.
        impl_path = os.path.join(out_dir, f"{type_def.type_name}Validator.cpp")
        with open(impl_path, "w", encoding="utf-8") as cf:
            cf.write("// Intentionally left empty; all validator logic is header-only.\n")
        print(f"  ✓ Generated implementation: {impl_path}")

        object_header_content = _generate_object_header(obj)
        object_header_path = os.path.join(out_dir, f"{type_def.type_name}.hpp")
        with open(object_header_path, "w", encoding="utf-8") as ohf:
            ohf.write(object_header_content)
        _run_clang_format(object_header_path)
        print(f"  ✓ Generated validated object: {object_header_path}")

    print("\nGeneration completed successfully!")


def main(argv: List[str]) -> int:
    global _type_registry

    argv = _pop_namespace_arg(argv)
    if len(argv) < 3:
        prog = os.path.basename(argv[0]) if argv else "model_validator_code_generator.py"
        print(
            f"Usage: {prog} <schema-yaml-file> <output-dir>\n"
            "  schema-yaml-file: Path to the YAML definition file\n"
            "  output-dir:       Directory to write generated files\n"
        )
        return 1

    schema_file = argv[1]
    out_dir = argv[2]

    # Types visible to this spec: boxpp's (spec/types in boxpp), the project's
    # spec/types (found walking up from the schema), legacy `type: external` specs.
    _type_registry = load_registry_or_exit(schema_file)

    try:
        _generate_from_file(schema_file, out_dir)
    except Exception as exc:  # pragma: no cover - surfaced to caller
        print(f"Error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":  # pragma: no cover
    raise SystemExit(main(sys.argv))
