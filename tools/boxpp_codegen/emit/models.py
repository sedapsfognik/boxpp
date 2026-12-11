"""C++ models: `<Model>.hpp` (the immutable model) and `<Model>Validator.hpp` (the only
way to build one), plus `<Model>Validator.cpp` (every non-template member of the
validator, compiled once), from a model spec. An enum
spec is handed to emit/enums.py.

    boxpp models <spec.yaml>... -o <dir> [--namespace <ns>]
"""

from __future__ import annotations


import os
import re
import sys
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple

from boxpp_codegen.common.output import banner, write_file
from boxpp_codegen.common.naming import camel as camel_case
from boxpp_codegen.spec.external import ExternalTypeInfo
from boxpp_codegen.spec.types import TypeRegistry, TypeSpecError, load_registry_or_exit, resolve_field_constraints
from boxpp_codegen.spec.models import ModelSpecError, flatten_model, is_derived_model, load_spec
from boxpp_codegen.spec.enums import find_enum_spec, parse_enum_yaml
from boxpp_codegen.emit.enums import generate_enum_header

# C++ namespace of the project's enums (and their helpers): set by run().
# boxpp's own specs use the default.
_GENERATED_NS = "boxpp"

# Registry of derived types (spec/types, boxpp's uuid/base64/timestamp/ms,
# legacy `type: external` specs), loaded in run() for the spec being generated.
_type_registry: TypeRegistry = TypeRegistry()

# Set while generating a derived model (spec `type: <ParentModel>`): the parent's
# name and its resolved definition, for the explicit upcast toParent(model).
_derivation_parent: Optional[str] = None
_derivation_parent_def: Optional["ModelDef"] = None

# The spec file being generated, named in every file's banner.
_source: str = ""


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
    excluded: List[int] = field(default_factory=list)  # `except: [..]`: integers the range allows but the field doesn't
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
class ModelDef:
    object_name: str
    description: str = ""
    fields: List[FieldConstraint] = field(default_factory=list)
    consts: List[FieldConstraint] = field(default_factory=list)  # `const:` fields, kept out of `fields`


def _split_consts(defn: "ModelDef") -> None:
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


# ------------------------ Reading the model spec ------------------------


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


def _text(value) -> str:
    """A description as one line (YAML block scalars fold into it)."""
    return " ".join(str(value).split()) if value is not None else ""


def _scalar(value) -> str:
    """A scalar as the spec wrote it: null, true/false, 7, text."""
    if value is None:
        return "null"
    if isinstance(value, bool):
        return "true" if value else "false"
    return str(value)


def _number(value):
    """minimum/maximum: an int, else a float (YAML reads `1e3` as a string); None if neither."""
    if isinstance(value, bool):
        return None
    if isinstance(value, (int, float)):
        return value
    for convert in (int, float):
        try:
            return convert(str(value))
        except ValueError:
            pass
    return None


def _unwrap(value: str, wrapper: str) -> Optional[str]:
    """`optional<T>` / `array<T>` -> T (nested brackets kept); None if `value` isn't one."""
    if not (value.startswith(wrapper + "<") and value.endswith(">")):
        return None
    depth, start = 1, len(wrapper) + 1
    for i in range(start, len(value)):
        depth += {"<": 1, ">": -1}.get(value[i], 0)
        if depth == 0:
            return value[start:i].strip()
    return None


def _fill(template: str, expr: str) -> str:
    """A wrap/unwrap `template` with `{value}` replaced by `expr` (e.g. `*opt`, an optional
    dereferenced after its has_value() check), parenthesized where a postfix follows it."""
    return re.sub(r"\{value\}(?=\s*(?:\.|->|\[|\())", lambda _: f"({expr})", template).replace("{value}", expr)


def _field_from_spec(field_name: str, props) -> FieldConstraint:
    """One `properties:` entry, keys read in their order (a later `type:` overrides `format: json`)."""
    c = FieldConstraint(field_name=field_name)
    for key, value in (props or {}).items() if isinstance(props, dict) else ():
        if key == "type":
            value = str(value).strip()
            inner = _unwrap(value, "optional")
            if inner is not None:
                c.is_required = False
                value = inner
            if value == "array":
                raise ModelSpecError(f"field '{field_name}' uses bare 'type: array'. "
                                     f"Use array<T> notation instead (e.g. array<i64>, array<MyModel>).")
            if value == "object":
                raise ModelSpecError(f"field '{field_name}' uses 'type: object'. Inline nested objects are not "
                                     f"supported. Extract the object into its own YAML model file and reference "
                                     f"it by name.")
            element = _unwrap(value, "array")
            if element is not None:
                c.is_array = True
                c.element_type = c.type = element
            else:
                c.type = value
            c.is_custom_type = _is_custom_type(c.type)
        elif key == "description":
            c.description = _text(value)
        elif key == "example":
            c.example = _scalar(value)
        elif key == "format":
            c.format = str(value)
            if c.type == "string" and c.format == "json":
                c.type = "json"
                c.is_custom_type = False
        elif key == "pattern":
            c.pattern = str(value)
        elif key == "ref":
            if c.type in {"integer_enum", "string_enum"}:
                c.enum_ref = str(value)
            else:
                c.ref_type = str(value)
        elif key == "minimum":
            c.min_value = _number(value)
        elif key == "maximum":
            c.max_value = _number(value)
        elif key == "except":
            if not isinstance(value, list) or any(isinstance(v, bool) or not isinstance(v, int) for v in value):
                print(f"ERROR: field '{c.field_name}': except must be a list of integers, got {value!r}", file=sys.stderr)
                sys.exit(1)
            c.excluded = sorted(set(value))
        elif key == "minLength":
            c.min_length = int(value)
        elif key == "maxLength":
            c.max_length = int(value)
        elif key == "const":
            c.const_value = _scalar(value)
        elif key == "default":
            if isinstance(value, bool):
                c.expected_bool = value
        elif key in {"nullable", "isNullable"}:
            c.is_nullable = value is True or str(value).lower() in {"true", "yes", "1"}
        elif key == "enum":
            c.enum_values = [str(v) for v in (value if isinstance(value, list) else [value])]
    return c


def _model_from_spec(data: Dict) -> ModelDef:
    """A model spec (flattened, if derived) as the generator's ModelDef."""
    properties = data.get("properties") or {}
    if not isinstance(properties, dict):
        raise ModelSpecError("`properties:` is a mapping of field names")
    return ModelDef(object_name=str(data.get("name") or "GeneratedValidator"),
                    description=_text(data.get("description")),
                    fields=[_field_from_spec(str(name), props) for name, props in properties.items()])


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
            "except": field.excluded or None,
        }
        try:
            merged = resolve_field_constraints(_type_registry, type_to_check, own,
                                               f"{schema_path}: field '{field.field_name}'")
        except TypeSpecError as exc:
            print(f"ERROR: {exc}", file=sys.stderr)
            sys.exit(1)
        field.min_value = merged.minimum
        field.max_value = merged.maximum
        field.excluded = merged.excluded
        field.min_length = merged.min_length
        field.max_length = merged.max_length
        field.pattern = merged.combined_pattern() or ""
        field.type = t.root
        return

    if field.is_custom_type and not field.is_array:
        enum = find_enum_spec(field.type, schema_path)
        if enum:
            field.enum_ref = field.type
            field.type, field.enum_values = enum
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
                    f", std::make_optional(static_cast<std::uint64_t>({field.min_length}))"
                )
            else:
                code += ", std::nullopt"
            if field.max_length is not None:
                code += (
                    f", std::make_optional(static_cast<std::uint64_t>({field.max_length}))"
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
        values = ", ".join(f'"{_escape_string(v)}"' for v in field.enum_values)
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
        parts.append(f", {is_optional}, {is_nullable}")
        if field.excluded:
            parts.append(f", std::vector<{int_type}>{{{', '.join(str(v) for v in field.excluded)}}}")
        parts.append("};")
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


def _generate_validator_members(defn: ModelDef) -> str:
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


def _generate_constructor_body(defn: ModelDef) -> str:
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


def _create_param_fields(defn: ModelDef) -> List[FieldConstraint]:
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
    if bf.is_custom_type and not bf.is_array and not bf.is_external_type and df.type == bf.type:
        # A nested model: the getter hands out a shared_ptr<const T>, create() takes a shared_ptr<T>.
        # Models are values, so the parent gets its own copy (null stays null for an optional one).
        return f"({getter} ? std::make_shared<{bf.type}>(*{getter}) : std::shared_ptr<{bf.type}>())"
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


def _generate_upcast(defn: ModelDef) -> Tuple[str, str]:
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
            f"    static std::shared_ptr<{parent}> to{parent}(const {model}& model) noexcept;\n\n")
    body = ",\n        ".join(args)
    definition = (f"inline std::shared_ptr<{parent}> {validator}::to{parent}(const {model}& model) noexcept\n{{\n"
                  f"    return {parent}Validator::create(\n        {body}).model;\n}}\n\n")
    return decl, definition


def _generate_header(defn: ModelDef) -> Tuple[str, str]:
    """Generate validator header that implements IModelValidator<Model>.
    
    The validator serves as factory (create methods) and serializer (write method).
    """
    model_name = defn.object_name
    class_name = f"{model_name}Validator"
    members = _generate_validator_members(defn)
    ctor_body = _generate_constructor_body(defn)
    
    # Collect dependencies
    enum_deps = _collect_enum_dependencies(defn)
    nested_deps = _collect_nested_object_dependencies(defn)
    
    # Generate validator implementations (to be placed after model include)
    create_from_params_impl = _generate_create_from_params_impl(defn)
    create_from_reader_impl = _generate_create_from_reader_impl(defn)
    write_impl = _generate_write_impl(defn)
    
    out = []
    out.append(f"{banner('models', _source)}\n#pragma once\n\n")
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

    # Array or nested-object fields are written as JSON text
    has_custom_array = any(f.is_array and f.is_custom_type for f in defn.fields)
    has_prim_array = any(f.is_array and not f.is_custom_type for f in defn.fields)
    has_nested_obj = any(not f.is_array and f.is_custom_type for f in defn.fields)
    impl_includes = []
    if has_custom_array or has_prim_array or has_nested_obj:
        # Nested models and arrays are written as JSON text (boxpp::writeNestedJson,
        # boxpp::JsonArrayText): the JSON library stays in boxpp's core.
        impl_includes.append("#include <boxpp/model/nested_json.hpp>\n")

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
    out.append("#include <string>\n")
    out.append("#include <utility>\n")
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
    out.append(f"    static CreateResult create(const Source& source) noexcept;\n\n")

    # Static create from pre-constructed reader (template, public API) — declaration only.
    # Only for readers: a model whose one field is an array would otherwise take its
    # create(const std::vector<…>&) call with a non-const vector here.
    out.append(f"    template <typename Reader, typename = std::enable_if_t<std::is_base_of_v<boxpp::IDataReader, Reader>>>\n")
    out.append(f"    static CreateResult create(Reader& reader) noexcept;\n\n")

    # Static write<OutputT> — declaration only
    out.append(f"    template <typename OutputT>\n")
    out.append(f"    static boxpp::WriteResult<OutputT> write(const {model_name}& model, std::string_view mimeType) noexcept;\n\n")

    # Static write(model, writer) — declaration only
    out.append(f"    static boxpp::WriteResult<> write(const {model_name}& model, boxpp::IDataWriter& writer) noexcept;\n\n")

    upcast_decl, upcast_def = _generate_upcast(defn)
    if upcast_decl:
        out.append(upcast_decl)

    # Public: virtual override, createFromReader, and constructor (needed for external instantiation)
    out.append(f"    CreateResult create(boxpp::IDataReader& reader) noexcept override;\n\n")
    out.append(f"    CreateResult createFromReader(boxpp::IDataReader& reader) noexcept;\n\n")
    out.append(f"    {class_name}() noexcept;\n\n")

    out.append("private:\n")

    # Field validators (private)
    if members:
        out.append(members + "\n\n")

    # Private instance methods — declarations only
    out.append(_generate_create_from_params_decl(defn))
    out.append("\n")
    out.append(f"    boxpp::WriteResult<> writeImpl(const {model_name}& model, boxpp::IDataWriter& writer) const noexcept;\n")

    out.append("};\n\n")

    # Templates stay in the header; every other member is defined once, in
    # <Model>Validator.cpp (see _generate_impl), so a translation unit that only
    # uses the validator compiles a declaration instead of the whole validator.
    out.append(f"template <typename Reader, typename Source>\n")
    out.append(f"inline {class_name}::CreateResult {class_name}::create(const Source& source) noexcept\n")
    out.append(f"{{\n")
    out.append(f"    Reader reader(source);\n")
    out.append(f"    {class_name} validator;\n")
    out.append(f"    return validator.createFromReader(reader);\n")
    out.append(f"}}\n\n")

    out.append(f"template <typename Reader, typename>\n")
    out.append(f"inline {class_name}::CreateResult {class_name}::create(Reader& reader) noexcept\n")
    out.append(f"{{\n")
    out.append(f"    {class_name} validator;\n")
    out.append(f"    return validator.createFromReader(reader);\n")
    out.append(f"}}\n\n")

    out.append(f"template <typename OutputT>\n")
    out.append(f"inline boxpp::WriteResult<OutputT> {class_name}::write(const {model_name}& model, std::string_view mimeType) noexcept\n")
    out.append(f"{{\n")
    out.append(f"    OutputT output{{}};\n")
    out.append(f"    const auto writer = boxpp::AdapterRegistry::instance().createWriter(mimeType, output);\n")
    out.append(f"    if (!writer)\n")
    out.append(f"        return {{ boxpp::noCodecRegistered(\"writer\", mimeType) }};\n")
    out.append(f"    const auto base = write(model, *writer);\n")
    out.append(f"    if (base.error)\n")
    out.append(f"        return {{ base.error }};\n")
    out.append(f"    return {{ std::nullopt, base.id, std::move(output) }};\n")
    out.append(f"}}\n\n")

    out.append(f"#include \"{model_name}.hpp\"\n")

    impl = []
    impl.append(f"{banner('models', _source)}\n")
    impl.append(f"#include \"{class_name}.hpp\"\n")
    impl.extend(impl_includes)
    impl.append("\n")
    impl.append(_generate_static_create_def(defn))
    impl.append("\n")

    impl.append(f"inline boxpp::WriteResult<> {class_name}::write(const {model_name}& model, boxpp::IDataWriter& writer) noexcept\n")
    impl.append(f"{{\n")
    impl.append(f"    const {class_name} validator;\n")
    impl.append(f"    auto result = validator.writeImpl(model, writer);\n")
    impl.append(f"    if (result.ok()) {{\n")
    impl.append(f"        const auto committed = writer.commit();\n")
    impl.append(f"        result.error = committed.error;\n")
    impl.append(f"        result.id = committed.id;\n")
    impl.append(f"    }}\n")
    impl.append(f"    return result;\n")
    impl.append(f"}}\n\n")

    impl.append(f"inline {class_name}::{class_name}() noexcept\n")
    impl.append(f"{{\n")
    if ctor_body:
        impl.append(ctor_body)
    impl.append(f"}}\n\n")

    impl.append(f"inline {class_name}::CreateResult {class_name}::create(boxpp::IDataReader& reader) noexcept\n")
    impl.append(f"{{\n")
    impl.append(f"    return createFromReader(reader);\n")
    impl.append(f"}}\n\n")

    impl.append(create_from_params_impl)
    impl.append(create_from_reader_impl)
    impl.append(write_impl)
    if upcast_def:
        impl.append("\n" + upcast_def)
    # Definitions in the .cpp are ordinary (non-inline) functions.
    impl_text = re.sub(r"^inline ", "", "".join(impl), flags=re.M)

    return "".join(out), impl_text


def _generate_static_create_decls(defn: ModelDef) -> str:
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
    out.append(f"    static CreateResult create({params}) noexcept;\n")
    
    return "".join(out)


def _generate_static_create_def(defn: ModelDef) -> str:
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
    out.append(f"inline {class_name}::CreateResult {class_name}::create({params}) noexcept\n")
    out.append(f"{{\n")
    out.append(f"    {class_name} validator;\n")
    if param_names:
        out.append(f"    return validator.createFromMemory({', '.join(param_names)});\n")
    else:
        out.append(f"    return validator.createFromMemory();\n")
    out.append(f"}}\n")
    return "".join(out)


def _generate_create_from_params_decl(defn: ModelDef) -> str:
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
        return "    CreateResult createFromMemory() noexcept;\n"
    return "    CreateResult createFromMemory(" + "".join(parts) + ") noexcept;\n"


def _collect_custom_type_dependencies(defn: ModelDef) -> List[str]:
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


def _collect_nested_object_dependencies(defn: ModelDef) -> List[str]:
    """Collect nested object types that need validators included."""
    deps = set()
    for f in defn.fields:
        if f.is_nested_object and f.nested_object_type:
            deps.add(f.nested_object_type)
    return sorted(deps)


def _enum_from_raw(f: FieldConstraint, enum_type: str, raw: str, target: str) -> List[str]:
    """C++ lines: the read wire value `raw` → the enum `target`, or an error.

    A value the enum does not have is an error, never a silently absent field;
    an integer outside the enum's underlying type is checked before the cast,
    so it cannot wrap into a valid value.
    """
    lines = [f"    if ({raw}.has_value()) {{\n"]
    if f.type == "integer_enum":
        underlying = f"std::underlying_type_t<{enum_type}>"
        lines.append(f"        const std::optional<{enum_type}> v =\n")
        lines.append(f"            static_cast<int64_t>(static_cast<{underlying}>(*{raw})) == *{raw}\n")
        lines.append(f"                ? {_GENERATED_NS}::fromInt<{enum_type}>(static_cast<{underlying}>(*{raw}))\n")
        lines.append(f"                : std::optional<{enum_type}>{{}};\n")
        shown = f"std::to_string(*{raw})"
    else:
        lines.append(f"        const auto v = {_GENERATED_NS}::fromString<{enum_type}>(*{raw});\n")
        shown = f"*{raw}"
    lines.append(f"        if (v.has_value()) {{\n")
    lines.append(f"            {target} = *v;\n")
    lines.append(f"        }} else {{\n")
    lines.append(f"            errors.add(\"[{f.field_name}] Field '{f.field_name}' has invalid enum value: \" + {shown});\n")
    lines.append(f"        }}\n")
    lines.append(f"    }}\n")
    return lines


def _collect_enum_dependencies(defn: ModelDef) -> List[str]:
    """The enum types the model's fields use (found by find_enum_spec)."""
    return sorted({f.enum_ref for f in defn.fields if f.type in {"integer_enum", "string_enum"} and f.enum_ref})


def _collect_external_type_includes(defn: ModelDef) -> List[str]:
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

def _generate_field_members(defn: ModelDef) -> str:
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


def _generate_getter_declarations(defn: ModelDef) -> str:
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


def _generate_getter_implementations(defn: ModelDef) -> str:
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

def _generate_object_header(defn: ModelDef) -> str:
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
    out.append(f"{banner('models', _source)}\n#pragma once\n\n")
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
    out.append(f"    // Only {validator_name} can name the key, so only it builds a {class_name} (with std::make_shared).\n")
    out.append("    struct ConstructKey {\n        explicit ConstructKey() = default;\n    };\n")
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
    out.append(_generate_private_ctor_decl(defn))
    out.append("\n")
    out.append("private:\n")
    out.append(members)
    out.append("};\n\n")
    out.append(private_ctor_def)
    out.append("\n")
    out.append(getter_impls)
    
    return "".join(out)


def _generate_private_ctor_decl(defn: ModelDef) -> str:
    """The constructor's declaration: public, but it takes the private ConstructKey, so only the
    validator (a friend) can call it, through std::make_shared."""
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
        return f"    explicit {class_name}(ConstructKey) noexcept {{}}\n"
    return f"    {class_name}(ConstructKey, " + "".join(parts) + ") noexcept;\n"


def _generate_private_ctor(defn: ModelDef) -> str:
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
    lines.append(f"inline {class_name}::{class_name}(ConstructKey, {params}) noexcept\n")
    
    # Member initializers in the members' declaration order (the spec's field order), which is
    # the order C++ initializes them in; the parameters keep their grouped order.
    initializers = []
    seen_init = set()
    for f in defn.fields:
        if f.field_name in seen_init:
            continue
        seen_init.add(f.field_name)
        initializers.append(f"{f.field_name}_(std::move({f.field_name}))")

    if initializers:
        lines.append("    : " + ", ".join(initializers) + " {\n")
    else:
        lines.append("{\n")
    lines.append("}\n\n")
    return "".join(lines)


def _generate_create_from_params_impl(defn: ModelDef) -> str:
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
    lines.append(f"inline {validator_name}::CreateResult {validator_name}::createFromMemory({params}) noexcept {{\n")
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
                            lines.append(f"        if ({f.field_name}->size() < {f.min_length}u) {{\n")
                            lines.append(f"            errors.add(\"[{f.field_name}] Field '{f.field_name}' length \" + std::to_string({f.field_name}->size()) + \" is less than minimum required length {f.min_length}\");\n")
                            lines.append("        }\n")
                        if has_max:
                            lines.append(f"        if ({f.field_name}->size() > {f.max_length}u) {{\n")
                            lines.append(f"            errors.add(\"[{f.field_name}] Field '{f.field_name}' length \" + std::to_string({f.field_name}->size()) + \" exceeds maximum allowed length {f.max_length}\");\n")
                            lines.append("        }\n")
                        lines.append("    }\n")
            if f.strong_type:
                # Every element must be a valid value of its strong type.
                container = f.field_name if f.is_required else f"*{f.field_name}"
                lines.append(f"    if ({f.field_name}.has_value()) {{\n" if not f.is_required else "    {\n")
                lines.append("        std::uint64_t i = 0;\n")
                lines.append(f"        for (const auto& element : {container}) {{\n")
                lines.append(f"            if (const auto r = {f.strong_type}::create(element.value()); r.error) {{\n")
                lines.append(f"                errors.add(\"[{f.field_name}][\" + std::to_string(i) + \"] \" + *r.error);\n")
                lines.append("            }\n")
                lines.append("            ++i;\n")
                lines.append("        }\n")
                lines.append("    }\n")
            continue
        if f.is_custom_type:
            continue
        if f.is_external_type:
            # Derived/external types: check the wire value against the type's
            # constraints narrowed by the field's own.
            if f.is_nullable or not (f.min_value is not None or f.max_value is not None or f.excluded or f.min_length is not None
                                     or f.max_length is not None or f.pattern or f.strong_type):
                continue
            ext = f.external_type_info
            validator_var = f"{f.field_name}Validator_"
            if f.is_required:
                wire = ext.unwrap.replace("{value}", f.field_name)
                lines.append(f"    if (const auto err = {validator_var}.validateValue({wire})) {{\n")
                lines.append(f"        errors.add(\"[{f.field_name}] \" + *err);\n")
                lines.append("    }\n")
            else:
                wire = _fill(ext.unwrap, f"*{f.field_name}")
                lines.append(f"    if ({f.field_name}.has_value()) {{\n")
                lines.append(f"        if (const auto err = {validator_var}.validateValue({wire})) {{\n")
                lines.append(f"            errors.add(\"[{f.field_name}] \" + *err);\n")
                lines.append("        }\n")
                lines.append("    }\n")
            continue

        validator_name_var = f"{f.field_name}Validator_"

        if f.type == "string_enum":
            if not f.is_required:
                lines.append(f"    if ({f.field_name}.has_value()) {{\n")
                lines.append(f"        if (const auto sv = {_GENERATED_NS}::toString(*{f.field_name})) {{\n")
                lines.append(f"            if (const auto err = {validator_name_var}.validateValue(std::string(*sv))) {{\n")
                lines.append(f"                errors.add(\"[{f.field_name}] \" + *err);\n")
                lines.append("            }\n")
                lines.append("        }\n")
                lines.append("    }\n")
            else:
                lines.append(f"    if (const auto sv = {_GENERATED_NS}::toString({f.field_name})) {{\n")
                lines.append(f"        if (const auto err = {validator_name_var}.validateValue(std::string(*sv))) {{\n")
                lines.append(f"            errors.add(\"[{f.field_name}] \" + *err);\n")
                lines.append("        }\n")
                lines.append("    }\n")
        elif not f.is_required:
            lines.append(f"    if ({f.field_name}.has_value()) {{\n")
            lines.append(f"        if (const auto err = {validator_name_var}.validateValue(*{f.field_name})) {{\n")
            lines.append(f"            errors.add(\"[{f.field_name}] \" + *err);\n")
            lines.append("        }\n")
            lines.append("    }\n")
        else:
            lines.append(f"    if (const auto err = {validator_name_var}.validateValue({f.field_name})) {{\n")
            lines.append(f"        errors.add(\"[{f.field_name}] \" + *err);\n")
            lines.append("    }\n")

    lines.append("\n")
    lines.append("    if (!errors.empty()) {\n")
    lines.append("        return {nullptr, errors.str()};\n")
    lines.append("    }\n\n")

    if param_names:
        lines.append(f"    return {{std::make_shared<{model_name}>({model_name}::ConstructKey{{}}, {', '.join(param_names)})}};\n")
    else:
        lines.append(f"    return {{std::make_shared<{model_name}>({model_name}::ConstructKey{{}})}};\n")
    lines.append("}\n\n")
    return "".join(lines)


def _generate_create_from_reader_impl(defn: ModelDef) -> str:
    model_name = defn.object_name
    validator_name = f"{model_name}Validator"

    lines = []
    lines.append(f"inline {validator_name}::CreateResult {validator_name}::createFromReader(boxpp::IDataReader& reader) noexcept {{\n")
    lines.append("    boxpp::ErrorList errors;\n\n")
    for c in defn.consts:
        camel = camel_case(c.field_name)
        cpp = _get_primitive_type_name(c.type)
        lines.append(f"    // {c.field_name} is const {c.const_value}: it may be left out; when given it must be {c.const_value}\n")
        lines.append(f"    std::optional<{cpp}> {camel};\n")
        lines.append(f"    if (const auto readErr = {_build_reader_call(c, camel, 'reader')}; readErr.has_value()) {{\n")
        lines.append(f"        errors.add(*readErr);\n")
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

        camel = camel_case(f.field_name)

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
                    lines.append(f"        std::uint64_t arrSize = 0;\n")
                    lines.append(f"        if (const auto sizeErr = reader.getArrayFieldSize(\"{f.field_name}\", arrSize); sizeErr.has_value()) {{\n")
                    lines.append(f"            errors.add(*sizeErr);\n")
                    lines.append(f"        }} else {{\n")
                    lines.append(f"            for (std::uint64_t i = 0; i < arrSize; ++i) {{\n")
                    lines.append(f"                const auto elemReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                    lines.append(f"                if (!elemReader) continue;\n")
                    lines.append(f"                const auto [item, itemErr] = {elem_validator}::template create<boxpp::IDataReader>(*elemReader);\n")
                    lines.append(f"                if (itemErr.has_value()) return {{nullptr, *itemErr}};\n")
                    lines.append(f"                if (item) {camel}.push_back(*item);\n")
                    lines.append(f"            }}\n")
                    lines.append(f"        }}\n")
                    lines.append(f"    }}\n")
                else:
                    lines.append(f"    {member_type} {camel};\n")
                    lines.append(f"    {{\n")
                    lines.append(f"        std::uint64_t arrSize = 0;\n")
                    lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arrSize);\n")
                    lines.append(f"        if (arrSize > 0) {{\n")
                    lines.append(f"            {camel}.emplace();\n")
                    lines.append(f"            for (std::uint64_t i = 0; i < arrSize; ++i) {{\n")
                    lines.append(f"                const auto elemReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                    lines.append(f"                if (!elemReader) continue;\n")
                    lines.append(f"                const auto [item, itemErr] = {elem_validator}::template create<boxpp::IDataReader>(*elemReader);\n")
                    lines.append(f"                if (itemErr.has_value()) return {{nullptr, *itemErr}};\n")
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
                        lines.append(f"        std::uint64_t arrSize = 0;\n")
                        lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arrSize);\n")
                        lines.append(f"        for (std::uint64_t i = 0; i < arrSize; ++i) {{\n")
                        lines.append(f"            const auto elemReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                        lines.append(f"            if (!elemReader) continue;\n")
                        lines.append(f"            std::optional<{transport_primitive}> rawVal;\n")
                        lines.append(f"            elemReader->{reader_method}(\"value\", rawVal);\n")
                        wrap_expr = _fill(ext.wrap, "*rawVal")
                        lines.append(f"            if (rawVal.has_value()) {camel}.push_back({wrap_expr});\n")
                        lines.append(f"        }}\n")
                        lines.append(f"    }}\n")
                    else:
                        lines.append(f"    {member_type} {camel};\n")
                        lines.append(f"    {{\n")
                        lines.append(f"        std::uint64_t arrSize = 0;\n")
                        lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arrSize);\n")
                        lines.append(f"        if (arrSize > 0) {{\n")
                        lines.append(f"            {camel}.emplace();\n")
                        lines.append(f"            for (std::uint64_t i = 0; i < arrSize; ++i) {{\n")
                        lines.append(f"                const auto elemReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                        lines.append(f"                if (!elemReader) continue;\n")
                        lines.append(f"                std::optional<{transport_primitive}> rawVal;\n")
                        lines.append(f"                elemReader->{reader_method}(\"value\", rawVal);\n")
                        wrap_expr = _fill(ext.wrap, "*rawVal")
                        lines.append(f"                if (rawVal.has_value()) {camel}->push_back({wrap_expr});\n")
                        lines.append(f"            }}\n")
                        lines.append(f"        }}\n")
                        lines.append(f"    }}\n")
                else:
                    reader_method = _get_reader_method_for_cpp_type(elem_type)
                    if f.is_required:
                        lines.append(f"    std::vector<{elem_type}> {camel};\n")
                        lines.append(f"    {{\n")
                        lines.append(f"        std::uint64_t arrSize = 0;\n")
                        lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arrSize);\n")
                        lines.append(f"        for (std::uint64_t i = 0; i < arrSize; ++i) {{\n")
                        lines.append(f"            const auto elemReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                        lines.append(f"            if (!elemReader) continue;\n")
                        lines.append(f"            std::optional<{elem_type}> elemVal;\n")
                        lines.append(f"            elemReader->{reader_method}(\"value\", elemVal);\n")
                        lines.append(f"            if (elemVal.has_value()) {camel}.push_back(*elemVal);\n")
                        lines.append(f"        }}\n")
                        lines.append(f"    }}\n")
                    else:
                        lines.append(f"    {member_type} {camel};\n")
                        lines.append(f"    {{\n")
                        lines.append(f"        std::uint64_t arrSize = 0;\n")
                        lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arrSize);\n")
                        lines.append(f"        if (arrSize > 0) {{\n")
                        lines.append(f"            {camel}.emplace();\n")
                        lines.append(f"            for (std::uint64_t i = 0; i < arrSize; ++i) {{\n")
                        lines.append(f"                const auto elemReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                        lines.append(f"                if (!elemReader) continue;\n")
                        lines.append(f"                std::optional<{elem_type}> elemVal;\n")
                        lines.append(f"                elemReader->{reader_method}(\"value\", elemVal);\n")
                        lines.append(f"                if (elemVal.has_value()) {camel}->push_back(*elemVal);\n")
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
            lines.append(f"    if (const auto nestedReader = reader.getNestedObjectField(\"{f.field_name}\")) {{\n")
            lines.append(f"        const auto [nestedObj, nestedErr] = {nested_validator}::template create<boxpp::IDataReader>(*nestedReader);\n")
            lines.append(f"        if (nestedObj) {{\n")
            lines.append(f"            {camel} = std::const_pointer_cast<{nested_type}>(nestedObj);\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (nestedErr.has_value()) {{\n")
            lines.append(f"            errors.add(*nestedErr);\n")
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
                lines.append(f"    if (const auto readErr = {read_expr}; readErr.has_value()) {{\n")
                lines.append(f"        errors.add(*readErr);\n")
                lines.append(f"    }}\n")
                lines.append(f"    {member_type} {camel} = std::nullopt;\n")
                lines.extend(_enum_from_raw(f, enum_type, camel_raw, camel))
            else:
                if f.is_nullable:
                    lines.append(f"    if (!reader.isNullField(\"{f.field_name}\").has_value()) {{\n")
                    lines.append(f"        // field is null -- {camel_raw} stays nullopt, that is valid\n")
                    lines.append(f"    }} else if (const auto readErr = {read_expr}; readErr.has_value()) {{\n")
                    lines.append(f"        errors.add(*readErr);\n")
                    lines.append(f"    }} else if (!{camel_raw}.has_value()) {{\n")
                    lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
                    lines.append(f"    }}\n")
                else:
                    lines.append(f"    if (const auto readErr = {read_expr}; readErr.has_value()) {{\n")
                    lines.append(f"        errors.add(*readErr);\n")
                    lines.append(f"    }} else if (!{camel_raw}.has_value()) {{\n")
                    lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
                    lines.append(f"    }}\n")
                lines.append(f"    {member_type} {camel}{{}};\n")
                lines.extend(_enum_from_raw(f, enum_type, camel_raw, camel))

        else:
            primitive = _get_primitive_type_name(f.type)
            if f.is_external_type and f.external_type_info:
                ext = f.external_type_info
                gen_type = ext.gen_type
                camel_opt = f"{camel}Opt"
                read_expr = _build_reader_call(f, camel_opt, 'reader')
                lines.append(f"    std::optional<{primitive}> {camel_opt};\n")
                lines.append(f"    if (const auto readErr = {read_expr}; readErr.has_value()) {{\n")
                lines.append(f"        errors.add(*readErr);\n")
                if not f.is_required:
                    lines.append(f"    }}\n")
                    lines.append(f"    std::optional<{gen_type}> {camel};\n")
                    lines.append(f"    if ({camel_opt}.has_value()) {{\n")
                    wrap_expr = _fill(ext.wrap, f"*{camel_opt}")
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
                    lines.append(f"    }} else if (const auto readErr = {_build_reader_call(f, camel, 'reader')}; readErr.has_value()) {{\n")
                    lines.append(f"        errors.add(*readErr);\n")
                    lines.append(f"    }}\n")
                else:
                    lines.append(f"    {member_type} {camel};\n")
                    lines.append(f"    if (const auto readErr = {_build_reader_call(f, camel, 'reader')}; readErr.has_value()) {{\n")
                    lines.append(f"        errors.add(*readErr);\n")
                    lines.append(f"    }}\n")
            else:
                camel_opt = f"{camel}Opt"
                read_expr = _build_reader_call(f, camel_opt, 'reader')
                lines.append(f"    std::optional<{primitive}> {camel_opt};\n")
                if f.is_nullable:
                    lines.append(f"    if (!reader.isNullField(\"{f.field_name}\").has_value()) {{\n")
                    lines.append(f"        // field is null -- {camel_opt} stays nullopt, that is valid\n")
                    lines.append(f"    }} else if (const auto readErr = {read_expr}; readErr.has_value()) {{\n")
                    lines.append(f"        errors.add(*readErr);\n")
                    lines.append(f"    }} else if (!{camel_opt}.has_value()) {{\n")
                    lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
                    lines.append(f"    }}\n")
                else:
                    lines.append(f"    if (const auto readErr = {read_expr}; readErr.has_value()) {{\n")
                    lines.append(f"        errors.add(*readErr);\n")
                    lines.append(f"    }} else if (!{camel_opt}.has_value()) {{\n")
                    lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
                    lines.append(f"    }}\n")
                lines.append(f"    {primitive} {camel} = {camel_opt}.value_or({primitive}{{}});\n")

        lines.append("\n")

    all_vars = primitive_vars + nested_vars + array_vars
    if all_vars:
        lines.append(f"    const auto [model, memErr] = createFromMemory({', '.join(f'std::move({v})' for v in all_vars)});\n")
    else:
        lines.append(f"    const auto [model, memErr] = createFromMemory();\n")
    lines.append("    if (memErr.has_value()) {\n")
    lines.append("        errors.add(*memErr);\n")
    lines.append("    }\n")
    lines.append("    if (!errors.empty()) {\n")
    lines.append("        return {nullptr, errors.str()};\n")
    lines.append("    }\n")
    lines.append("    return {model, std::nullopt};\n")
    lines.append("}\n\n")
    return "".join(lines)


def _generate_write_impl(defn: ModelDef) -> str:
    model_name = defn.object_name
    validator_name = f"{model_name}Validator"

    has_writable_fields = bool(defn.fields) or bool(defn.consts)

    lines = []
    if defn.fields:
        lines.append(f"inline boxpp::WriteResult<> {validator_name}::writeImpl(const {model_name}& model, boxpp::IDataWriter& writer) const noexcept {{\n")
    elif defn.consts:
        lines.append(f"inline boxpp::WriteResult<> {validator_name}::writeImpl([[maybe_unused]] const {model_name}& model, boxpp::IDataWriter& writer) const noexcept {{\n")
    else:
        lines.append(f"inline boxpp::WriteResult<> {validator_name}::writeImpl([[maybe_unused]] const {model_name}& model, [[maybe_unused]] boxpp::IDataWriter& writer) const noexcept {{\n")

    if has_writable_fields:
        lines.append("    boxpp::ErrorList errors;\n\n")

    for c in defn.consts:
        value = f"std::string({model_name}::{_const_name(c)})" if _const_is_string(c) else f"{model_name}::{_const_name(c)}"
        lines.append(f"    if (const auto err = {_build_writer_call(c, value)}) {{\n")
        lines.append(f"        errors.add(*err);\n")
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
            lines.append(f"        if (const auto err = {_build_writer_call(f, '*' + getter)}) {{\n")
            lines.append(f"            errors.add(*err);\n")
            lines.append("        }\n")
            lines.append("    }\n")
        else:
            lines.append(f"    if (const auto err = {_build_writer_call(f, getter)}) {{\n")
            lines.append(f"        errors.add(*err);\n")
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
            lines.append(f"        boxpp::JsonArrayText arr;\n")
            lines.append(f"        for (const auto& elem : model.{fld}()) {{\n")
            lines.append(f"            const auto elemError = arr.addModel([&elem](boxpp::IDataWriter& elemWriter) {{ return {elem_validator}::write(elem, elemWriter); }});\n")
            lines.append(f"            if (elemError.has_value()) return {{ *elemError }};\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (const auto err = writer.setRawJsonField(\"{fld}\", arr.str())) {{\n")
            lines.append(f"            errors.add(*err);\n")
            lines.append(f"        }}\n")
            lines.append(f"    }}\n")
        else:
            lines.append(f"    if (model.{fld}().has_value()) {{\n")
            lines.append(f"        boxpp::JsonArrayText arr;\n")
            lines.append(f"        for (const auto& elem : *model.{fld}()) {{\n")
            lines.append(f"            const auto elemError = arr.addModel([&elem](boxpp::IDataWriter& elemWriter) {{ return {elem_validator}::write(elem, elemWriter); }});\n")
            lines.append(f"            if (elemError.has_value()) return {{ *elemError }};\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (const auto err = writer.setRawJsonField(\"{fld}\", arr.str())) {{\n")
            lines.append(f"            errors.add(*err);\n")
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
            lines.append(f"        boxpp::JsonArrayText arr;\n")
            lines.append(f"        for (const auto& elem : model.{fld}()) {{\n")
            lines.append(f"            arr.add({elem_expr});\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (const auto err = writer.setRawJsonField(\"{fld}\", arr.str())) {{\n")
            lines.append(f"            errors.add(*err);\n")
            lines.append(f"        }}\n")
            lines.append(f"    }}\n")
        else:
            lines.append(f"    if (model.{fld}().has_value()) {{\n")
            lines.append(f"        boxpp::JsonArrayText arr;\n")
            lines.append(f"        for (const auto& elem : *model.{fld}()) {{\n")
            lines.append(f"            arr.add({elem_expr});\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (const auto err = writer.setRawJsonField(\"{fld}\", arr.str())) {{\n")
            lines.append(f"            errors.add(*err);\n")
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
            lines.append(f"        const auto nestedResult = boxpp::writeNestedJson([&model](boxpp::IDataWriter& nestedWriter) {{ return {obj_validator}::write(*model.{fld}(), nestedWriter); }});\n")
            lines.append(f"        if (nestedResult.error.has_value()) return {{ *nestedResult.error }};\n")
            lines.append(f"        if (!nestedResult.data.has_value()) return {{ std::string(\"[{fld}] no JSON written\") }};\n")
            lines.append(f"        if (const auto err = writer.setRawJsonField(\"{fld}\", *nestedResult.data)) {{\n")
            lines.append(f"            errors.add(*err);\n")
            lines.append(f"        }}\n")
            lines.append(f"    }}\n")
        else:
            # Optional nested object: a null CPtr encodes "absent" (same accessor
            # API as the required case), so test the pointer directly.
            lines.append(f"    if (model.{fld}()) {{\n")
            lines.append(f"        const auto nestedResult = boxpp::writeNestedJson([&model](boxpp::IDataWriter& nestedWriter) {{ return {obj_validator}::write(*model.{fld}(), nestedWriter); }});\n")
            lines.append(f"        if (nestedResult.error.has_value()) return {{ *nestedResult.error }};\n")
            lines.append(f"        if (!nestedResult.data.has_value()) return {{ std::string(\"[{fld}] no JSON written\") }};\n")
            lines.append(f"        if (const auto err = writer.setRawJsonField(\"{fld}\", *nestedResult.data)) {{\n")
            lines.append(f"            errors.add(*err);\n")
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


def _generate_from_file(schema_path: str, out_dir: str) -> None:
    global _derivation_parent, _derivation_parent_def, _source
    _source = os.path.basename(schema_path)
    _derivation_parent, _derivation_parent_def = None, None
    print(f"Parsing schema definition from: {schema_path}")

    data = load_spec(schema_path)
    schema_type = data.get("type")
    if not schema_type:
        raise ModelSpecError(f"{schema_path} is missing a root-level 'type:' field. Every spec must declare its "
                             f"type (e.g. 'type: object', 'type: integer_enum', 'type: string_enum').")

    if schema_type in {"integer_enum", "string_enum"}:
        # The one enum generator (boxpp_codegen/emit/enums.py) writes it.
        name, description, values, groups, set_groups, pot_type, aliases = parse_enum_yaml(schema_path)
        print(f"Enum type found: {name} ({len(values)} values)")
        enum_content = generate_enum_header(_source, name, description, values, groups, set_groups, pot_type,
                                            aliases, _GENERATED_NS)
        enum_path = os.path.join(out_dir, f"{name}.hpp")
        write_file(enum_path, enum_content)
        print(f"  ✓ Generated enum: {enum_path}")
        return

    if is_derived_model(data, _type_registry):
        # A derived model (`type: <ParentModel>`) is generated from its flattened
        # spec: every inherited field plus its own (see boxpp_codegen/spec/models.py).
        flat = flatten_model(schema_path, _type_registry)
        parent_flat = flatten_model(flat.parent_path, _type_registry)
        print(f"Derived model: {' -> '.join(flat.chain)}")
        data = flat.data
        parent_def = _model_from_spec(parent_flat.data)
        for f in parent_def.fields:
            _resolve_field_refs(f, str(flat.parent_path))
        _split_consts(parent_def)
        _derivation_parent, _derivation_parent_def = flat.parent, parent_def
    elif schema_type == "object":
        flatten_model(schema_path, _type_registry)  # the model rules (`unique:`, `const:`, …)
    else:
        print(f"Skipping {schema_path}: type is '{schema_type}', not 'object'. No model generated.")
        return

    obj = _model_from_spec(data)
    print(f"\nGenerating validator for type: {obj.object_name} ({len(obj.fields)} fields)")
    for f in obj.fields:
        _resolve_field_refs(f, schema_path)
    _split_consts(obj)
    name = obj.object_name
    header_content, impl_content = _generate_header(obj)
    header_path = os.path.join(out_dir, f"{name}Validator.hpp")
    write_file(header_path, header_content)
    print(f"  ✓ Generated header: {header_path}")

    impl_path = os.path.join(out_dir, f"{name}Validator.cpp")
    write_file(impl_path, impl_content)
    print(f"  ✓ Generated implementation: {impl_path}")

    object_header_content = _generate_object_header(obj)
    object_header_path = os.path.join(out_dir, f"{name}.hpp")
    write_file(object_header_path, object_header_content)
    print(f"  ✓ Generated validated object: {object_header_path}")


def run(spec: str, out_dir: str, namespace: str = "boxpp") -> None:
    """Generate one model (or enum) spec into out_dir."""
    global _type_registry, _GENERATED_NS
    _GENERATED_NS = namespace
    # Types visible to this spec: boxpp's (spec/types in boxpp), the project's
    # spec/types (found walking up from the schema), legacy `type: external` specs.
    _type_registry = load_registry_or_exit(str(spec))
    _generate_from_file(str(spec), str(out_dir))
