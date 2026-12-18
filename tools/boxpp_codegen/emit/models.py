"""C++ models from a model spec, five files per model:

    <Model>.hpp              the immutable model, declared
    <Model>.cpp              its constructor, getters, fields() and operators
    <Model>Validator.hpp     the only way to build one (create, read, write), declared;
                             it includes <Model>Validator.tpp on its last line
    <Model>Validator.tpp     the validator's template members
    <Model>Validator.cpp     every other member of the validator

An enum spec is handed to emit/enums.py.

    boxpp models <spec.yaml>... -o <dir> [--namespace <ns>] [--model-namespace <ns>]

A project's models are global; `--model-namespace` puts them in a C++ namespace (boxpp's own
models: `boxpp::ServiceError`, service/spec/).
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
from boxpp_codegen.spec.models import ModelSpecError, check_nesting, flatten_model, is_derived_model, load_spec
from boxpp_codegen.spec.enums import find_enum_spec
from boxpp_codegen.emit.enums import write_enum

# C++ namespace of the project's enums (and their helpers): set by run().
# boxpp's own specs use the default.
_GENERATED_NS = "boxpp"

# C++ namespace the models themselves go in (`--model-namespace`): set by run(). Empty for a
# project's models, which are global.
_MODEL_NS = ""

# `--strict`: the models refuse a key they have no field for (boxpp's settings). A service's settings
# model is strict without it: it derives from the spec's generated settings base, which says so.
_STRICT = False

# Registry of derived types (spec/types, boxpp's uuid/base64/timestamp/ms,
# legacy `type: external` specs), loaded in run() for the spec being generated.
_type_registry: TypeRegistry = TypeRegistry()

# Set while generating a derived model (spec `type: <ParentModel>`): every ancestor up the
# `type:` chain (parent first, then grandparent, …, the root model), each with its resolved
# definition, for the explicit upcasts to<Ancestor>(model).
_derivation_ancestors: List[Tuple[str, "ModelDef"]] = []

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
    strict: bool = False  # a key the model has no field for is an error (settings), not ignored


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
                    fields=[_field_from_spec(str(name), props) for name, props in properties.items()],
                    strict=_STRICT or bool(data.get("strict")))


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

    if field.is_custom_type and field.is_array:
        # array<SomeEnum>: a vector of the enum, each element read and written like a scalar
        # field of that enum; anything else is an array of models.
        enum = find_enum_spec(field.element_type, schema_path)
        if enum:
            field.enum_ref = field.element_type
            field.type, field.enum_values = enum
            field.element_type = field.type
            field.is_custom_type = False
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

_ENUM_KINDS = {"integer_enum", "string_enum"}


def _is_enum_array(field: FieldConstraint) -> bool:
    """`array<SomeEnum>`: a std::vector of the enum."""
    return field.is_array and field.type in _ENUM_KINDS and bool(field.enum_ref)


def _get_array_element_type(field: FieldConstraint) -> str:
    if _is_enum_array(field):
        return f"{_GENERATED_NS}::{field.enum_ref}"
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
        # A nested model is held by value (a model is a value; never null by construction)
        return field.type
    if field.type == "integer_enum" and field.enum_ref:
        return f"{_GENERATED_NS}::{field.enum_ref}"
    if field.type == "string_enum" and field.enum_ref:
        return f"{_GENERATED_NS}::{field.enum_ref}"
    return _get_primitive_type_name(field.type)


def _is_nested_model(field: FieldConstraint) -> bool:
    """A field whose type is another model (not an array of them)."""
    return field.is_custom_type and not field.is_array


def _holds_optional(field: FieldConstraint) -> bool:
    """The member is a std::optional: an optional field, or a nullable nested model (null is
    absent). A required nullable primitive keeps its plain type (null reads as its default)."""
    return not field.is_required or (_is_nested_model(field) and field.is_nullable)


def _get_member_type(field: FieldConstraint) -> str:
    base = _get_base_field_type(field)
    return f"std::optional<{base}>" if _holds_optional(field) else base


def _unique_fields(defn: "ModelDef") -> List[FieldConstraint]:
    """The model's fields in the flattened spec's order (parents' first), each once: the order
    of the members, the constructor, create(...) and the comparisons."""
    out: List[FieldConstraint] = []
    seen: set = set()
    for f in defn.fields:
        if f.field_name not in seen:
            seen.add(f.field_name)
            out.append(f)
    return out


def _is_float_array(f: FieldConstraint) -> bool:
    """An array of f32/f64 (not of a strong type: its create() already refuses NaN)."""
    return f.is_array and not f.strong_type and _get_array_element_type(f) in {"double", "float"}


def _create_param(f: FieldConstraint) -> str:
    """One parameter of create(...) / createFromMemory(...): a required scalar by value, the
    rest by const reference."""
    base = _get_base_field_type(f)
    if _is_scalar_type(base) and not _holds_optional(f):
        return f"{base} {camel_case(f.field_name)}"
    return f"const {_get_member_type(f)}& {camel_case(f.field_name)}"


def _create_params(defn: "ModelDef") -> str:
    return ", ".join(_create_param(f) for f in _unique_fields(defn))


def _param_names(defn: "ModelDef") -> List[str]:
    """The C++ names of create()'s parameters and Fields' members: camelCase (`public_id` → `publicId`)."""
    return [camel_case(f.field_name) for f in _unique_fields(defn)]


def _get_reader_method_for_cpp_type(cpp_type: str) -> str:
    """Map a C++ primitive type name to its DataReader getter method."""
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
    """Map a C++ primitive type name to its DataWriter setter method (on 'writer')."""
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
    """Fields in the order of the static create(...) parameters: the spec's order."""
    return _unique_fields(defn)


def _upcast_value(expr: str, df: FieldConstraint, bf: FieldConstraint) -> str:
    """A derived model's field value converted to the parent field's C++ type."""
    d_type = df.external_type_info.gen_type if (df.is_external_type and df.external_type_info) else None
    b_type = bf.external_type_info.gen_type if (bf.is_external_type and bf.external_type_info) else None
    if d_type == b_type or not df.strong_type:
        return expr
    if bf.strong_type:
        return f"boxpp::detail::StrongTypeAccess::make<{bf.strong_type}>(({expr}).value())"
    return f"({expr}).value()"


def _upcast_arg(df: FieldConstraint, bf: FieldConstraint) -> Tuple[List[str], str]:
    """The parent's create() argument for one field, from `model`: (the statements that build it
    first, the expression). An array of strong values is converted element by element into a
    local vector before the call."""
    getter = f"model.{camel_case(df.field_name)}()"
    needs_conversion = _upcast_value("x", df, bf) != "x"
    if not needs_conversion:
        if _get_member_type(df) == _get_member_type(bf):
            return [], getter
        return [], f"{_get_member_type(bf)}({getter})"  # required → optional (or nullable nested model)
    elem_type = _get_array_element_type(bf) if bf.is_array else _get_base_field_type(bf)
    if bf.is_array:
        converted = _upcast_value("element", df, bf)
        local = f"{camel_case(df.field_name)}Values"
        if df.is_required:
            statements = [f"std::vector<{elem_type}> {local};",
                          f"{local}.reserve({getter}.size());",
                          f"for (const auto& element : {getter}) {{",
                          f"    {local}.push_back({converted});",
                          "}"]
            return statements, local if bf.is_required else f"std::optional<std::vector<{elem_type}>>({local})"
        statements = [f"std::optional<std::vector<{elem_type}>> {local};",
                      f"if ({getter}) {{",
                      f"    {local}.emplace();",
                      f"    for (const auto& element : *{getter}) {{",
                      f"        {local}->push_back({converted});",
                      "    }",
                      "}"]
        return statements, local
    if df.is_required:
        value = _upcast_value(getter, df, bf)
        return [], value if bf.is_required else f"std::optional<{elem_type}>({value})"
    return [], (f"({getter} ? std::optional<{elem_type}>({_upcast_value('*' + getter, df, bf)}) "
                f": std::optional<{elem_type}>())")


def _generate_upcast(defn: ModelDef, ancestor: str, ancestor_def: ModelDef) -> Tuple[str, str]:
    """(declaration, definition) of `static Ancestor toAncestor(const Model&)`: the ancestor, by
    value, built through its validator from this model's values for the ancestor's fields."""
    model = defn.object_name
    validator = f"{model}Validator"
    by_name = {f.field_name: f for f in defn.fields + defn.consts}
    consts = {c.field_name for c in defn.consts if _const_is_string(c)}
    statements: List[str] = []
    args: List[str] = []
    for bf in _create_param_fields(ancestor_def):
        if bf.field_name in consts:
            args.append(f"std::string(model.{camel_case(bf.field_name)}())")
            continue
        before, arg = _upcast_arg(by_name[bf.field_name], bf)
        statements += before
        args.append(arg)
    decl = (f"    /// The {ancestor} this {model} derives from (spec `type:` chain), by value. Every {model} is\n"
            f"    /// a valid {ancestor}, so this always succeeds; it is the only conversion between them.\n"
            f"    static {ancestor} to{ancestor}(const {model}& model) noexcept;\n\n")
    body = "".join(f"\n        {a}," for a in args)
    built = "".join(f"    {line}\n" for line in statements)
    definition = (f"{ancestor} {validator}::to{ancestor}(const {model}& model) noexcept\n{{\n"
                  f"{built}"
                  f"    const {ancestor}Validator::CreateResult result = {ancestor}Validator::create({ancestor}::Fields{{{body}\n    }});\n"
                  f"    if (result.model) {{\n"
                  f"        return *result.model;\n"
                  f"    }}\n"
                  f"    boxpp::fatal(\"{validator}::to{ancestor}: a valid {model} is not a valid {ancestor}: \" +\n"
                  f"                 result.error.value_or(\"no model\"));\n"
                  f"}}\n\n")
    return decl, definition


def _generate_upcasts(defn: ModelDef) -> Tuple[str, str]:
    """to<Ancestor>() for every ancestor up the `type:` chain, parent first."""
    pairs = [_generate_upcast(defn, name, ancestor_def) for name, ancestor_def in _derivation_ancestors]
    return "".join(d for d, _ in pairs), "".join(d for _, d in pairs)


def _generate_header(defn: ModelDef) -> Tuple[str, str, str]:
    """Generate validator header that implements ModelValidator<Model>.
    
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
    out.append("#include <boxpp/model/CreateResult.hpp>\n")
    out.append("#include <boxpp/model/ModelValidator.hpp>\n")
    out.append("#include <boxpp/model/NoCodecRegistered.hpp>\n")
    out.append("#include <boxpp/model/WriteResult.hpp>\n")
    out.append("#include <boxpp/validators/ObjectValidatorBase.hpp>\n")
    out.append("#include <boxpp/validators/field/IntegerFieldValidator.hpp>\n")
    out.append("#include <boxpp/validators/field/StringFieldValidator.hpp>\n")
    out.append("#include <boxpp/validators/field/BoolFieldValidator.hpp>\n")
    out.append("#include <boxpp/validators/field/StringEnumFieldValidator.hpp>\n")
    out.append("#include <boxpp/validators/field/IntegerEnumFieldValidator.hpp>\n")
    out.append("#include <boxpp/validators/field/DoubleFieldValidator.hpp>\n")
    out.append("#include <boxpp/validators/field/JsonFieldValidator.hpp>\n")
    out.append("#include <boxpp/validators/field/AnyElementValidator.hpp>\n")
    out.append("#include <boxpp/validators/field/ArrayFieldValidator.hpp>\n")
    out.append("#include <boxpp/validators/field/NestedObjectFieldValidator.hpp>\n")  # Always include for friend declaration
    out.append("#include <boxpp/adapters/DataReader.hpp>\n")
    out.append("#include <boxpp/adapters/DataWriter.hpp>\n")
    out.append("#include <boxpp/adapters/DataReaderFactory.hpp>\n")
    out.append("#include <boxpp/adapters/AdapterRegistry.hpp>\n")

    # Array or nested-object fields are written as JSON text
    has_custom_array = any(f.is_array and f.is_custom_type for f in defn.fields)
    has_prim_array = any(f.is_array and not f.is_custom_type for f in defn.fields)
    has_nested_obj = any(not f.is_array and f.is_custom_type for f in defn.fields)
    impl_includes = []
    if has_custom_array or has_prim_array or has_nested_obj:
        # Nested models and arrays are written as JSON text (boxpp::writeJsonText,
        # boxpp::JsonArrayText): the JSON library stays in boxpp's core.
        impl_includes.append("#include <boxpp/model/JsonArrayText.hpp>\n")
        impl_includes.append("#include <boxpp/model/JsonText.hpp>\n")
    if any(_is_float_array(f) for f in defn.fields):
        impl_includes.append("#include <cmath>\n")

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
    
    # The enums and their conversions (an IntegerEnumFieldValidator<E> member reads through
    # boxpp::fromInt<E>, which enums/<E>Conversions.hpp declares)
    for enum_type in enum_deps:
        out.append(f"#include \"enums/{enum_type}.hpp\"\n")
        out.append(f"#include \"enums/{enum_type}Conversions.hpp\"\n")

    # Add external type includes (e.g. <chrono>)
    for ext_inc in _collect_external_type_includes(defn):
        out.append(f"#include {ext_inc}\n")

    # Derived model: every ancestor's validator (for the upcasts)
    for ancestor, _ in _derivation_ancestors:
        out.append(f"#include \"{ancestor}Validator.hpp\"\n")
    if _derivation_ancestors:
        out.append("#include <vector>\n")
    
    out.append("#include <cstdint>\n")
    out.append("#include <memory>\n")
    out.append("#include <optional>\n")
    out.append("#include <sstream>\n")
    out.append("#include <boxpp/validators/ErrorList.hpp>\n")
    out.append("#include <string>\n")
    out.append("#include <utility>\n")
    out.append("\n")
    
    # The model, complete: create(const {model_name}::Fields&) names its Fields
    out.append(f"#include \"{model_name}.hpp\"\n\n")
    
    out.append(f"class {class_name} : public boxpp::ObjectValidatorBase, public boxpp::ModelValidator<{model_name}> {{\n")
    out.append("public:\n")
    # Public: the field validators NestedObjectFieldValidator and ArrayFieldValidator build one.
    out.append(f"    {class_name}() noexcept;\n\n")

    out.append(_generate_static_create_decls(defn))
    out.append("\n")

    out.append(f"    /// Reads a {model_name} from `source` through a `Reader` (e.g. `create<boxpp::NlohmannJsonReader>(text)`).\n")
    out.append(f"    template <typename Reader, typename Source>\n")
    out.append(f"    static CreateResult create(const Source& source) noexcept;\n\n")

    out.append(f"    /// Reads a {model_name} from a reader that is already open (a SQL row, a nested object).\n")
    out.append(f"    static CreateResult read(boxpp::DataReader& reader) noexcept;\n\n")

    out.append(f"    /// Writes `model` as `mimeType` into a new `Output` (e.g. `write<nlohmann::json>(model, \"application/json\")`).\n")
    out.append(f"    template <typename Output>\n")
    out.append(f"    static boxpp::WriteResult<Output> write(const {model_name}& model, std::string_view mimeType) noexcept;\n\n")

    out.append(f"    static boxpp::WriteResult<> write(const {model_name}& model, boxpp::DataWriter& writer) noexcept;\n\n")

    upcast_decl, upcast_def = _generate_upcasts(defn)
    if upcast_decl:
        out.append(upcast_decl)

    # Public: the interface's create(reader) and createFromReader.
    out.append(f"    CreateResult create(boxpp::DataReader& reader) noexcept override;\n\n")
    out.append(f"    CreateResult createFromReader(boxpp::DataReader& reader) noexcept;\n\n")

    out.append("private:\n")
    # The field validators build a nested model's or an element's validator.
    out.append(f"    template <typename> friend class boxpp::NestedObjectFieldValidator;\n")
    out.append(f"    template <typename> friend class boxpp::ArrayFieldValidator;\n")
    out.append(f"    template <typename> friend struct boxpp::detail::ElementValidatorInvoker;\n\n")

    out.append(_generate_create_from_params_decl(defn))
    out.append("\n")
    out.append(f"    boxpp::WriteResult<> writeImpl(const {model_name}& model, boxpp::DataWriter& writer) const noexcept;\n")

    if members:
        out.append("\n" + members + "\n")

    out.append("};\n\n")
    out.append(f"#include \"{class_name}.tpp\"\n")

    # The template members: <Model>Validator.tpp, included at the end of the header.
    templates = []
    templates.append(f"{banner('models', _source)}\n")
    templates.append(f"// The template members of {class_name} (included at the end of {class_name}.hpp).\n\n")
    templates.append(f"template <typename Reader, typename Source>\n")
    templates.append(f"{class_name}::CreateResult {class_name}::create(const Source& source) noexcept\n")
    templates.append(f"{{\n")
    templates.append(f"    Reader reader(source);\n")
    templates.append(f"    {class_name} validator;\n")
    templates.append(f"    return validator.createFromReader(reader);\n")
    templates.append(f"}}\n\n")
    templates.append(f"template <typename Output>\n")
    templates.append(f"boxpp::WriteResult<Output> {class_name}::write(const {model_name}& model, std::string_view mimeType) noexcept\n")
    templates.append(f"{{\n")
    templates.append(f"    Output output{{}};\n")
    templates.append(f"    const std::unique_ptr<boxpp::DataWriter> writer = boxpp::AdapterRegistry::instance().createWriter(mimeType, output);\n")
    templates.append(f"    if (!writer) {{\n")
    templates.append(f"        return {{boxpp::noCodecRegistered(\"writer\", mimeType)}};\n")
    templates.append(f"    }}\n")
    templates.append(f"    const boxpp::WriteResult<> written = write(model, *writer);\n")
    templates.append(f"    if (written.error) {{\n")
    templates.append(f"        return {{written.error}};\n")
    templates.append(f"    }}\n")
    templates.append(f"    return {{std::nullopt, written.id, std::move(output)}};\n")
    templates.append(f"}}\n")
    templates.append(_generate_single_field_create_def(defn))

    impl = []
    impl.append(f"{banner('models', _source)}\n")
    impl.append(f"#include \"{class_name}.hpp\"\n")
    impl.extend(impl_includes)
    if upcast_def:
        impl.append("#include <boxpp/Fatal.hpp>\n")
    impl.append("\n")
    impl.append(_generate_static_create_def(defn))
    impl.append("\n")
    impl.append(_generate_fields_create_def(defn))
    impl.append("\n")

    impl.append(f"{class_name}::CreateResult {class_name}::read(boxpp::DataReader& reader) noexcept\n")
    impl.append(f"{{\n")
    impl.append(f"    {class_name} validator;\n")
    impl.append(f"    return validator.createFromReader(reader);\n")
    impl.append(f"}}\n\n")

    impl.append(f"boxpp::WriteResult<> {class_name}::write(const {model_name}& model, boxpp::DataWriter& writer) noexcept\n")
    impl.append(f"{{\n")
    impl.append(f"    const {class_name} validator;\n")
    impl.append(f"    const boxpp::WriteResult<> written = validator.writeImpl(model, writer);\n")
    impl.append(f"    if (!written.ok()) {{\n")
    impl.append(f"        return written;\n")
    impl.append(f"    }}\n")
    impl.append(f"    const boxpp::CommitResult committed = writer.commit();\n")
    impl.append(f"    return {{committed.error, committed.id}};\n")
    impl.append(f"}}\n\n")

    impl.append(f"{class_name}::{class_name}() noexcept\n")
    impl.append(f"{{\n")
    if ctor_body:
        impl.append(ctor_body)
    impl.append(f"}}\n\n")

    impl.append(f"{class_name}::CreateResult {class_name}::create(boxpp::DataReader& reader) noexcept\n")
    impl.append(f"{{\n")
    impl.append(f"    return createFromReader(reader);\n")
    impl.append(f"}}\n\n")

    impl.append(create_from_params_impl)
    impl.append(create_from_reader_impl)
    impl.append(write_impl)
    if upcast_def:
        impl.append("\n" + upcast_def)
    return "".join(out), "".join(templates), "".join(impl)


def _single_field(defn: ModelDef) -> Optional[FieldConstraint]:
    fields = _unique_fields(defn)
    return fields[0] if len(fields) == 1 else None


def _fields_parameter(defn: ModelDef) -> str:
    """The parameter of create(Fields): by value for a one-field model, so that a Fields variable
    goes there and not to the template create(value) (a tie is won by the plain function); by
    const reference otherwise."""
    model = defn.object_name
    return f"{model}::Fields fields" if _single_field(defn) is not None else f"const {model}::Fields& fields"


def _generate_static_create_decls(defn: ModelDef) -> str:
    """create(fields…), one parameter per field in the spec's order, and create(Fields).

    A braced list always means Fields: create(fields…) takes one argument per field, so with two
    or more it can't take a braced list, and with none it takes no argument. With exactly one it
    is a template (a braced list deduces nothing), which takes anything that converts to the field."""
    example = f".{camel_case(_unique_fields(defn)[0].field_name)} = …" if _unique_fields(defn) else ""
    fields_create = (f"    /// The fields by name: `create({{{example}}})` (C++20), `create({{…}})` in member order\n"
                     f"    /// (C++17). Validates like create(fields…).\n"
                     f"    static CreateResult create({_fields_parameter(defn)}) noexcept;\n")
    single = _single_field(defn)
    if single is None:
        return f"    static CreateResult create({_create_params(defn)}) noexcept;\n" + fields_create
    return (f"    /// One field: a template, so that a braced list goes to create(Fields). `value` is\n"
            f"    /// anything that converts to {_get_member_type(single)}.\n"
            f"    template <typename Value>\n"
            f"    static CreateResult create(Value&& {camel_case(single.field_name)}) noexcept;\n" + fields_create)


def _generate_single_field_create_def(defn: ModelDef) -> str:
    """The template create(value) of a model with one field, defined in <Model>Validator.tpp."""
    single = _single_field(defn)
    if single is None:
        return ""
    class_name = f"{defn.object_name}Validator"
    return (f"\ntemplate <typename Value>\n"
            f"{class_name}::CreateResult {class_name}::create(Value&& {camel_case(single.field_name)}) noexcept\n"
            f"{{\n"
            f"    {class_name} validator;\n"
            f"    return validator.createFromMemory(std::forward<Value>({camel_case(single.field_name)}));\n"
            f"}}\n")


def _generate_static_create_def(defn: ModelDef) -> str:
    """The static create(fields…) (a template in <Model>Validator.tpp for one field)."""
    if _single_field(defn) is not None:
        return ""
    class_name = f"{defn.object_name}Validator"
    out = []
    out.append(f"{class_name}::CreateResult {class_name}::create({_create_params(defn)}) noexcept\n")
    out.append(f"{{\n")
    out.append(f"    {class_name} validator;\n")
    out.append(f"    return validator.createFromMemory({', '.join(_param_names(defn))});\n")
    out.append(f"}}\n")
    return "".join(out)


def _generate_fields_create_def(defn: ModelDef) -> str:
    """create(Fields): the fields, in the spec's order, to createFromMemory."""
    class_name = f"{defn.object_name}Validator"
    names = _param_names(defn)
    param = _fields_parameter(defn) if names else f"const {defn.object_name}::Fields& /*fields*/"
    args = ", ".join(f"fields.{n}" for n in names)
    return (f"{class_name}::CreateResult {class_name}::create({param}) noexcept\n"
            f"{{\n"
            f"    {class_name} validator;\n"
            f"    return validator.createFromMemory({args});\n"
            f"}}\n")


def _generate_create_from_params_decl(defn: ModelDef) -> str:
    """Generate declaration for createFromMemory(params...) method."""
    return f"    CreateResult createFromMemory({_create_params(defn)}) noexcept;\n"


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
        lines.append(f"        const std::optional<{enum_type}> knownValue =\n")
        lines.append(f"            static_cast<int64_t>(static_cast<{underlying}>(*{raw})) == *{raw}\n")
        lines.append(f"                ? {_GENERATED_NS}::fromInt<{enum_type}>(static_cast<{underlying}>(*{raw}))\n")
        lines.append(f"                : std::optional<{enum_type}>{{}};\n")
        shown = f"std::to_string(*{raw})"
    else:
        lines.append(f"        const std::optional<{enum_type}> knownValue = {_GENERATED_NS}::fromString<{enum_type}>(*{raw});\n")
        shown = f"*{raw}"
    lines.append(f"        if (knownValue.has_value()) {{\n")
    lines.append(f"            {target} = *knownValue;\n")
    lines.append(f"        }} else {{\n")
    lines.append(f"            errors.add(\"[{f.field_name}] Field '{f.field_name}' has invalid enum value: \" + {shown});\n")
    lines.append(f"        }}\n")
    lines.append(f"    }}\n")
    return lines


def _enum_array_from_reader(f: FieldConstraint, var: str) -> List[str]:
    """C++ lines: an `array<SomeEnum>` field read element by element into `var`, each element as
    a scalar field of the enum is (an integer_enum a number, a string_enum its name). An element
    that isn't one of the enum's values is an error naming its index. A required array must be
    there; an optional one is std::nullopt when the field is absent."""
    enum_type = f"{_GENERATED_NS}::{f.enum_ref}"
    at = f"\"[{f.field_name}][\" + std::to_string(i) + \"]"
    if f.type == "integer_enum":
        underlying = f"std::underlying_type_t<{enum_type}>"
        raw_type, read = "int64_t", "getInt64Field"
        convert = [f"const std::optional<{enum_type}> knownValue =",
                   f"    static_cast<int64_t>(static_cast<{underlying}>(*raw)) == *raw",
                   f"        ? {_GENERATED_NS}::fromInt<{enum_type}>(static_cast<{underlying}>(*raw))",
                   f"        : std::optional<{enum_type}>{{}};"]
        shown = "std::to_string(*raw)"
    else:
        raw_type, read = "std::string", "getStringField"
        convert = [f"const std::optional<{enum_type}> knownValue = {_GENERATED_NS}::fromString<{enum_type}>(*raw);"]
        shown = "*raw"

    def loop(target: str, indent: str) -> List[str]:
        body = [f"for (std::uint64_t i = 0; i < arraySize; ++i) {{",
                f"    const std::unique_ptr<boxpp::DataReader> elementReader = reader.getArrayFieldElement(\"{f.field_name}\", i);",
                "    if (!elementReader) {",
                f"        errors.add({at} could not be read\");",
                "        continue;",
                "    }",
                f"    std::optional<{raw_type}> raw;",
                f"    if (const std::optional<std::string> readError = elementReader->{read}(\"value\", raw); readError.has_value()) {{",
                f"        errors.add({at} \" + *readError);",
                "        continue;",
                "    }",
                "    if (!raw.has_value()) {",
                f"        errors.add({at} is required\");",
                "        continue;",
                "    }"]
        body += [f"    {line}" for line in convert]
        body += ["    if (knownValue.has_value()) {",
                 f"        {target}.push_back(*knownValue);",
                 "    } else {",
                 f"        errors.add({at} has invalid enum value: \" + {shown});",
                 "    }",
                 "}"]
        return [f"{indent}{line}\n" for line in body]

    lines = [f"    {_get_member_type(f)} {var};\n", "    {\n", "        std::uint64_t arraySize = 0;\n"]
    if f.is_required:
        lines.append(f"        if (const std::optional<std::string> sizeError = reader.getArrayFieldSize(\"{f.field_name}\", arraySize); sizeError.has_value()) {{\n")
        lines.append("            errors.add(*sizeError);\n")
        lines.append("        }\n")
        lines.extend(loop(var, "        "))
    else:
        lines.append(f"        if (!reader.getArrayFieldSize(\"{f.field_name}\", arraySize).has_value()) {{\n")
        lines.append(f"            std::vector<{enum_type}> elements;\n")
        lines.extend(loop("elements", "            "))
        lines.append(f"            {var} = std::move(elements);\n")
        lines.append("        }\n")
    lines.append("    }\n")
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
    lines: List[str] = []
    for f in _unique_fields(defn):
        if f.strong_type and f.is_required and not f.is_array:
            # Strong types have no default constructor; the model's constructor sets every member.
            lines.append(f"    {_get_member_type(f)} {camel_case(f.field_name)}_{{boxpp::detail::StrongTypeAccess::placeholder<{f.strong_type}>()}};\n")
        elif _is_nested_model(f) and not _holds_optional(f):
            # A model has no default constructor either; the model's constructor sets it.
            lines.append(f"    {_get_member_type(f)} {camel_case(f.field_name)}_;\n")
        else:
            lines.append(f"    {_get_member_type(f)} {camel_case(f.field_name)}_{{}};\n")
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


def _getter_return_type(f: FieldConstraint) -> str:
    """A scalar by value, anything else (a nested model, an optional, a vector, a string) by
    const reference."""
    if _holds_optional(f):
        return f"const {_get_member_type(f)}&"
    base = _get_base_field_type(f)
    return base if _is_scalar_type(base) else f"const {base}&"


def _generate_getter_declaration(f: FieldConstraint) -> str:
    """Generate getter declaration (without body) for class definition."""
    return f"    {_getter_return_type(f)} {camel_case(f.field_name)}() const noexcept;\n"


def _generate_getter_implementations(defn: ModelDef) -> str:
    """The getters, defined in <Model>.cpp."""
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
    """A getter, defined in <Model>.cpp."""
    return (f"{_getter_return_type(f)} {class_name}::{camel_case(f.field_name)}() const noexcept\n"
            f"{{\n    return {camel_case(f.field_name)}_;\n}}\n\n")


def _fields_member(f: FieldConstraint) -> str:
    """One member of M::Fields: the model's member type, named like the spec field. A std::optional
    starts as std::nullopt and an array empty; a required field has no default, so leaving out a
    required strong type or model doesn't compile."""
    member_type = _get_member_type(f)
    if _holds_optional(f):
        return f"        {member_type} {camel_case(f.field_name)} = std::nullopt;\n"
    if f.is_array:
        return f"        {member_type} {camel_case(f.field_name)} = {{}};\n"
    return f"        {member_type} {camel_case(f.field_name)};\n"


def _generate_fields_struct(defn: ModelDef) -> str:
    """`struct M::Fields`: every field, in the spec's order, by name."""
    cls = defn.object_name
    validator = f"{cls}Validator"
    members = "".join(_fields_member(f) for f in _unique_fields(defn))
    return (f"    /// Every field of a {cls}, in the spec's order, named as in the spec: what\n"
            f"    /// {validator}::create(Fields) validates (C++20: `create({{.name = …}})`, only the\n"
            f"    /// fields that mean something) and fields() returns. A required field has no default; an\n"
            f"    /// optional one is std::nullopt, an array empty.\n"
            f"    struct Fields {{\n{members}    }};\n\n")


def _generate_fields_function_decl(defn: ModelDef) -> str:
    """`fields()`: a copy of the model's values."""
    cls = defn.object_name
    return (f"    /// This {cls}'s values, to derive a changed one: `auto f = m.fields(); f.x = …; "
            f"{cls}Validator::create(f)`.\n"
            f"    Fields fields() const noexcept;\n\n")


def _generate_fields_impl(defn: ModelDef) -> str:
    cls = defn.object_name
    values = ", ".join(f"{camel_case(f.field_name)}_" for f in _unique_fields(defn))
    return f"{cls}::Fields {cls}::fields() const noexcept\n{{\n    return Fields{{{values}}};\n}}\n\n"


def _digest_primitive(primitive: str, value: str) -> str:
    """The line that adds one primitive value to the digest."""
    if primitive == "std::string":
        return f"target.addText({value});"
    if primitive == "bool":
        return f"target.addNumber({value} ? 1 : 0);"
    if primitive in ("double", "float"):
        return f"target.addFloat({value});"
    return f"target.addNumber(static_cast<std::uint64_t>({value}));"


def _digest_value(field: FieldConstraint, expr: str) -> str:
    """The line that adds one value of the field's type (an array's element) to the digest."""
    if field.type == "json":
        return f"target.addText({expr});"
    if field.type == "string_enum" and field.enum_ref:
        return f"target.addText(std::string({_GENERATED_NS}::toString({expr}).value_or(\"\")));"
    if field.type == "integer_enum" and field.enum_ref:
        return f"target.addNumber(static_cast<std::uint64_t>({expr}));"
    if field.is_custom_type:
        return f"{expr}.addTo(target);"
    if field.is_external_type and field.external_type_info:
        ext = field.external_type_info
        return _digest_primitive(_get_primitive_type_name(ext.transport_type), ext.unwrap.replace("{value}", expr))
    element = field.element_type if field.is_array and field.element_type else field.type
    return _digest_primitive(_get_primitive_type_name(element), expr)


def _digest_field(field: FieldConstraint) -> List[str]:
    """The lines that add one field to the digest: a presence flag for an optional, the size then
    the elements for an array."""
    member = f"{camel_case(field.field_name)}_"
    lines: List[str] = []
    indent = "    "
    value = member
    if _holds_optional(field):
        lines.append(f"    target.addNumber({member} ? 1 : 0);")
        lines.append(f"    if ({member})")
        lines.append("    {")
        indent = "        "
        value = "present"
        lines.append(f"{indent}const {_get_base_field_type(field)}& present = *{member};")
    if field.is_array:
        lines.append(f"{indent}target.addNumber({value}.size());")
        lines.append(f"{indent}for (const {_get_array_element_type(field)}& element : {value})")
        lines.append(f"{indent}{{")
        lines.append(f"{indent}    {_digest_value(field, 'element')}")
        lines.append(f"{indent}}}")
    else:
        lines.append(f"{indent}{_digest_value(field, value)}")
    if _holds_optional(field):
        lines.append("    }")
    return lines


def _generate_digest_decls(defn: ModelDef) -> str:
    cls = defn.object_name
    return (f"    /// A stable digest of this {cls}'s values: FNV-1a 64 over its fields in the spec's order, as\n"
            f"    /// 16 hex digits, the same on every machine and build while the spec stays the same (a\n"
            f"    /// part of an idempotency key, a shard). Not cryptographic.\n"
            f"    std::string digest() const noexcept;\n"
            f"    /// Adds this {cls}'s values to `target`, as digest() does (a model holding it adds it so).\n"
            f"    void addTo(boxpp::Fnv1a& target) const noexcept;\n")


def _generate_digest_impls(defn: ModelDef) -> str:
    cls = defn.object_name
    body = [line for f in _unique_fields(defn) for line in _digest_field(f)]
    parameter = "boxpp::Fnv1a& target" if body else "boxpp::Fnv1a& /*target*/"
    return (f"std::string {cls}::digest() const noexcept\n{{\n    boxpp::Fnv1a target;\n    addTo(target);\n    return target.hex();\n}}\n\n"
            f"void {cls}::addTo({parameter}) const noexcept\n{{\n" + "".join(line + "\n" for line in body) + "}\n\n")


def _generate_to_json_decl(defn: ModelDef) -> str:
    cls = defn.object_name
    return (f"    /// This {cls} as compact JSON text, written by its validator through the JSON adapter the\n"
            f"    /// build compiles (boxpp::writeJsonText): for words people read, an error or a log line.\n"
            f"    /// The text is the adapter's (nlohmann orders the keys by name, RapidJSON keeps the spec's\n"
            f"    /// order); a key that must stay the same takes digest().\n"
            f"    std::string toJson() const noexcept;\n")


def _generate_to_json_impl(defn: ModelDef) -> str:
    """toJson(): what the validator writes, as text. A valid model always writes, so a failure is a
    programming error (boxpp::fatal)."""
    cls = defn.object_name
    validator = f"{cls}Validator"
    return (f"std::string {cls}::toJson() const noexcept\n{{\n"
            f"    const boxpp::WriteResult<std::string> written = boxpp::writeJsonText([this](boxpp::DataWriter& writer) {{ return {validator}::write(*this, writer); }});\n"
            f"    if (written.data) {{\n"
            f"        return *written.data;\n"
            f"    }}\n"
            f"    boxpp::fatal(\"{cls}::toJson: a valid {cls} does not write: \" + written.error.value_or(\"no text\"));\n"
            f"}}\n\n")


def _generate_comparison_decls(defn: ModelDef) -> str:
    cls = defn.object_name
    return (f"    /// Field by field, in the spec's order: equal when every field is; ordered lexicographically,\n"
            f"    /// so a {cls} can key a std::map.\n"
            f"    bool operator==(const {cls}& other) const noexcept;\n"
            f"    bool operator!=(const {cls}& other) const noexcept;\n"
            f"    bool operator<(const {cls}& other) const noexcept;\n")


def _generate_comparison_impls(defn: ModelDef) -> str:
    """==, != and <: std::tie of every field, in the spec's order (a model without fields is
    equal to every other)."""
    cls = defn.object_name
    fields = _unique_fields(defn)
    if not fields:
        equal, less, other = "true", "false", "/*other*/"
    else:
        mine = ", ".join(f"{camel_case(f.field_name)}_" for f in fields)
        theirs = ", ".join(f"other.{camel_case(f.field_name)}_" for f in fields)
        equal = f"std::tie({mine}) == std::tie({theirs})"
        less = f"std::tie({mine}) < std::tie({theirs})"
        other = "other"
    return (f"bool {cls}::operator==(const {cls}& {other}) const noexcept\n{{\n    return {equal};\n}}\n\n"
            f"bool {cls}::operator!=(const {cls}& other) const noexcept\n{{\n    return !(*this == other);\n}}\n\n"
            f"bool {cls}::operator<(const {cls}& {other}) const noexcept\n{{\n    return {less};\n}}\n\n")


def _generate_object_header(defn: ModelDef) -> Tuple[str, str]:
    """(<Model>.hpp, <Model>.cpp): the immutable model, declared, and its members, defined.

    A model is built only through its validator's create() (the constructor takes a ConstructKey
    only the validator can make) and is read and written only by the validator.
    """
    class_name = defn.object_name
    validator_name = f"{class_name}Validator"
    deps = _collect_custom_type_dependencies(defn)
    enum_deps = _collect_enum_dependencies(defn)

    out: List[str] = []
    out.append(f"{banner('models', _source)}\n#pragma once\n\n")
    out.append("#include <boxpp/Fnv1a.hpp>\n")
    out.append("#include <boxpp/model/Model.hpp>\n")
    out.append("#include <memory>\n")
    out.append("#include <optional>\n")
    out.append("#include <string>\n")
    out.append("#include <vector>\n")
    out.append("#include <cstdint>\n")
    if any(_const_is_string(c) for c in defn.consts):
        out.append("#include <string_view>\n")
    for dep in deps:
        if dep == class_name:
            continue
        out.append(f"#include \"{dep}.hpp\"\n")
    for enum_dep in enum_deps:
        out.append(f"#include \"enums/{enum_dep}.hpp\"\n")
    for ext_inc in _collect_external_type_includes(defn):
        out.append(f"#include {ext_inc}\n")

    # The enum types by their own name, as the members below spell them (already so in their own
    # namespace)
    if enum_deps and _MODEL_NS != _GENERATED_NS:
        out.append("\n")
        for enum_dep in enum_deps:
            out.append(f"using {_GENERATED_NS}::{enum_dep};\n")

    out.append("\n")
    out.append(f"class {validator_name};\n\n")

    out.append(f"class {class_name} : public boxpp::Model {{\n")
    out.append("public:\n")
    out.append(f"    using Ptr = std::shared_ptr<{class_name}>;\n")
    out.append(f"    using CPtr = std::shared_ptr<const {class_name}>;\n")
    out.append("\n")
    out.append(_generate_fields_struct(defn))
    out.append(f"    // Only {validator_name} can make a key, so only it builds a {class_name} (with std::make_shared).\n")
    out.append(f"    class ConstructKey {{\n        friend class {validator_name};\n        explicit ConstructKey() noexcept = default;\n    }};\n\n")
    out.append(_generate_private_ctor_decl(defn))
    out.append("\n")
    for c in defn.consts:
        out.append(f"    /// `{c.field_name}: const {c.const_value}` in the spec — the same for every {class_name}.\n")
        out.append(f"    static {_const_cpp_type(c)} {camel_case(c.field_name)}() noexcept;\n")
    if defn.consts:
        out.append("\n")
    out.append(_generate_fields_function_decl(defn))
    out.append(_generate_getter_declarations(defn))
    out.append("\n")
    out.append(_generate_comparison_decls(defn))
    out.append("\n")
    out.append(_generate_digest_decls(defn))
    out.append(_generate_to_json_decl(defn))
    if defn.consts:
        out.append("\n")
    for c in defn.consts:
        out.append(f"    static constexpr {_const_cpp_type(c)} {_const_name(c)} = {_const_literal(c)};\n")
    out.append("\n")
    out.append("private:\n")
    out.append(_generate_field_members(defn))
    out.append("};\n")

    impl: List[str] = []
    impl.append(f"{banner('models', _source)}\n")
    impl.append(f"#include \"{class_name}.hpp\"\n\n")
    # toJson(): the validator writes the model through boxpp's JSON adapter
    impl.append(f"#include \"{validator_name}.hpp\"\n\n")
    impl.append("#include <boxpp/Fatal.hpp>\n")
    impl.append("#include <boxpp/model/JsonText.hpp>\n\n")
    string_enums = sorted({f.enum_ref for f in _unique_fields(defn) if f.type == "string_enum" and f.enum_ref})
    for enum_type in string_enums:
        impl.append(f"#include \"enums/{enum_type}Conversions.hpp\"\n")
    if string_enums:
        impl.append("\n")
    if _unique_fields(defn):
        impl.append("#include <tuple>\n#include <utility>\n\n")
    impl.append(_generate_private_ctor(defn))
    impl.append("\n")
    for c in defn.consts:
        cpp = _const_cpp_type(c)
        impl.append(f"{cpp} {class_name}::{camel_case(c.field_name)}() noexcept\n{{\n    return {_const_name(c)};\n}}\n\n")
    impl.append(_generate_fields_impl(defn))
    impl.append(_generate_getter_implementations(defn))
    impl.append(_generate_comparison_impls(defn))
    impl.append(_generate_digest_impls(defn))
    impl.append(_generate_to_json_impl(defn))
    return "".join(out), "".join(impl)


def _ctor_params(defn: ModelDef) -> str:
    """The constructor's parameters: every field by value (moved into its member), in the spec's order."""
    return ", ".join(f"{_get_member_type(f)} {camel_case(f.field_name)}" for f in _unique_fields(defn))


def _generate_private_ctor_decl(defn: ModelDef) -> str:
    """The constructor's declaration: public, but it takes a ConstructKey, which only the
    validator (its friend) can make, so only it calls the constructor, through std::make_shared."""
    class_name = defn.object_name
    params = _ctor_params(defn)
    comment = f"    // Public for std::make_shared; only {class_name}Validator can make a ConstructKey.\n"
    if not params:
        return comment + f"    explicit {class_name}(ConstructKey) noexcept;\n"
    return comment + f"    {class_name}(ConstructKey, {params}) noexcept;\n"


def _generate_private_ctor(defn: ModelDef) -> str:
    """The constructor: every field moved into its member."""
    class_name = defn.object_name
    params = _ctor_params(defn)
    if not params:
        return f"{class_name}::{class_name}(ConstructKey /*key*/) noexcept\n{{\n}}\n"
    initializers = "\n    , ".join(f"{camel_case(f.field_name)}_(std::move({camel_case(f.field_name)}))" for f in _unique_fields(defn))
    return (f"{class_name}::{class_name}(ConstructKey /*key*/, {params}) noexcept\n"
            f"    : {initializers}\n"
            "{\n}\n")


def _generate_create_from_params_impl(defn: ModelDef) -> str:
    model_name = defn.object_name
    validator_name = f"{model_name}Validator"
    params = _create_params(defn)
    param_names = _param_names(defn)

    lines = []
    lines.append(f"{validator_name}::CreateResult {validator_name}::createFromMemory({params}) noexcept\n{{\n")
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
                        lines.append(f"    if ({camel_case(f.field_name)}.size() < {f.min_length}u) {{\n")
                        lines.append(f"        errors.add(\"[{f.field_name}] Field '{f.field_name}' length \" + std::to_string({camel_case(f.field_name)}.size()) + \" is less than minimum required length {f.min_length}\");\n")
                        lines.append("    }\n")
                    if has_max:
                        lines.append(f"    if ({camel_case(f.field_name)}.size() > {f.max_length}u) {{\n")
                        lines.append(f"        errors.add(\"[{f.field_name}] Field '{f.field_name}' length \" + std::to_string({camel_case(f.field_name)}.size()) + \" exceeds maximum allowed length {f.max_length}\");\n")
                        lines.append("    }\n")
                else:
                    if has_min or has_max:
                        lines.append(f"    if ({camel_case(f.field_name)}.has_value()) {{\n")
                        if has_min:
                            lines.append(f"        if ({camel_case(f.field_name)}->size() < {f.min_length}u) {{\n")
                            lines.append(f"            errors.add(\"[{f.field_name}] Field '{f.field_name}' length \" + std::to_string({camel_case(f.field_name)}->size()) + \" is less than minimum required length {f.min_length}\");\n")
                            lines.append("        }\n")
                        if has_max:
                            lines.append(f"        if ({camel_case(f.field_name)}->size() > {f.max_length}u) {{\n")
                            lines.append(f"            errors.add(\"[{f.field_name}] Field '{f.field_name}' length \" + std::to_string({camel_case(f.field_name)}->size()) + \" exceeds maximum allowed length {f.max_length}\");\n")
                            lines.append("        }\n")
                        lines.append("    }\n")
            if f.strong_type:
                # Every element must be a valid value of its strong type.
                container = camel_case(f.field_name) if f.is_required else f"*{camel_case(f.field_name)}"
                lines.append(f"    if ({camel_case(f.field_name)}.has_value()) {{\n" if not f.is_required else "    {\n")
                lines.append("        std::uint64_t i = 0;\n")
                lines.append(f"        for (const auto& element : {container}) {{\n")
                lines.append(f"            if (const boxpp::ValueResult<{f.strong_type}> checked = {f.strong_type}::create(element.value()); checked.error) {{\n")
                lines.append(f"                errors.add(\"[{f.field_name}][\" + std::to_string(i) + \"] \" + *checked.error);\n")
                lines.append("            }\n")
                lines.append("            ++i;\n")
                lines.append("        }\n")
                lines.append("    }\n")
            elif _is_float_array(f):
                # No NaN element: a model compares and orders field by field (see DoubleFieldValidator).
                container = camel_case(f.field_name) if f.is_required else f"*{camel_case(f.field_name)}"
                lines.append(f"    if ({camel_case(f.field_name)}.has_value()) {{\n" if not f.is_required else "    {\n")
                lines.append("        std::uint64_t i = 0;\n")
                lines.append(f"        for (const auto element : {container}) {{\n")
                lines.append("            if (std::isnan(element)) {\n")
                lines.append(f"                errors.add(\"[{f.field_name}][\" + std::to_string(i) + \"] is not a number (NaN)\");\n")
                lines.append("            }\n")
                lines.append("            ++i;\n")
                lines.append("        }\n")
                lines.append("    }\n")
            elif _is_enum_array(f):
                # Every element is one of the enum's values (a cast can make any other).
                container = camel_case(f.field_name) if f.is_required else f"*{camel_case(f.field_name)}"
                lines.append(f"    if ({camel_case(f.field_name)}.has_value()) {{\n" if not f.is_required else "    {\n")
                lines.append("        std::uint64_t i = 0;\n")
                lines.append(f"        for (const auto element : {container}) {{\n")
                lines.append(f"            if (!{_GENERATED_NS}::toString(element).has_value()) {{\n")
                lines.append(f"                errors.add(\"[{f.field_name}][\" + std::to_string(i) + \"] has invalid enum value: \" + "
                             f"std::to_string(static_cast<std::int64_t>({_GENERATED_NS}::toInt(element))));\n")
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
                wire = ext.unwrap.replace("{value}", camel_case(f.field_name))
                lines.append(f"    if (const std::optional<std::string> fieldError = {validator_var}.validateValue({wire})) {{\n")
                lines.append(f"        errors.add(\"[{f.field_name}] \" + *fieldError);\n")
                lines.append("    }\n")
            else:
                wire = _fill(ext.unwrap, f"*{camel_case(f.field_name)}")
                lines.append(f"    if ({camel_case(f.field_name)}.has_value()) {{\n")
                lines.append(f"        if (const std::optional<std::string> fieldError = {validator_var}.validateValue({wire})) {{\n")
                lines.append(f"            errors.add(\"[{f.field_name}] \" + *fieldError);\n")
                lines.append("        }\n")
                lines.append("    }\n")
            continue

        validator_name_var = f"{f.field_name}Validator_"

        if f.type == "string_enum":
            if not f.is_required:
                lines.append(f"    if ({camel_case(f.field_name)}.has_value()) {{\n")
                lines.append(f"        if (const std::optional<std::string_view> enumName = {_GENERATED_NS}::toString(*{camel_case(f.field_name)})) {{\n")
                lines.append(f"            if (const std::optional<std::string> fieldError = {validator_name_var}.validateValue(std::string(*enumName))) {{\n")
                lines.append(f"                errors.add(\"[{f.field_name}] \" + *fieldError);\n")
                lines.append("            }\n")
                lines.append("        }\n")
                lines.append("    }\n")
            else:
                lines.append(f"    if (const std::optional<std::string_view> enumName = {_GENERATED_NS}::toString({camel_case(f.field_name)})) {{\n")
                lines.append(f"        if (const std::optional<std::string> fieldError = {validator_name_var}.validateValue(std::string(*enumName))) {{\n")
                lines.append(f"            errors.add(\"[{f.field_name}] \" + *fieldError);\n")
                lines.append("        }\n")
                lines.append("    }\n")
        elif not f.is_required:
            lines.append(f"    if ({camel_case(f.field_name)}.has_value()) {{\n")
            lines.append(f"        if (const std::optional<std::string> fieldError = {validator_name_var}.validateValue(*{camel_case(f.field_name)})) {{\n")
            lines.append(f"            errors.add(\"[{f.field_name}] \" + *fieldError);\n")
            lines.append("        }\n")
            lines.append("    }\n")
        else:
            lines.append(f"    if (const std::optional<std::string> fieldError = {validator_name_var}.validateValue({camel_case(f.field_name)})) {{\n")
            lines.append(f"        errors.add(\"[{f.field_name}] \" + *fieldError);\n")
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
    reader_param = "boxpp::DataReader& reader" if (defn.fields or defn.consts) else "boxpp::DataReader& /*reader*/"
    lines.append(f"{validator_name}::CreateResult {validator_name}::createFromReader({reader_param}) noexcept\n{{\n")
    lines.append("    boxpp::ErrorList errors;\n\n")
    for c in defn.consts:
        camel = camel_case(c.field_name)
        cpp = _get_primitive_type_name(c.type)
        lines.append(f"    // {camel_case(c.field_name)} is const {c.const_value}: it may be left out; when given it must be {c.const_value}\n")
        lines.append(f"    std::optional<{cpp}> {camel};\n")
        lines.append(f"    if (const std::optional<std::string> readError = {_build_reader_call(c, camel, 'reader')}; readError.has_value()) {{\n")
        lines.append(f"        errors.add(*readError);\n")
        lines.append(f"    }} else if ({camel}.has_value() && *{camel} != {model_name}::{_const_name(c)}) {{\n")
        lines.append(f"        errors.add(\"[{c.field_name}] must be {c.const_value}\");\n")
        lines.append(f"    }}\n\n")

    seen: set = set()
    arg_vars = []        # createFromMemory's arguments, in the spec's order
    nested_vars = []     # nested models, read into a std::optional
    required_nested = []  # …that the model holds as a plain value: passed as *var after a check

    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)

        camel = camel_case(f.field_name)
        arg_vars.append(camel)

        # ── Arrays ────────────────────────────────────────────────────────
        if f.is_array:
            elem_type = _get_array_element_type(f)
            member_type = _get_member_type(f)
            if f.is_custom_type:
                elem_validator = f"{f.element_type or f.type}Validator"
                if f.is_required:
                    lines.append(f"    std::vector<{elem_type}> {camel};\n")
                    lines.append(f"    {{\n")
                    lines.append(f"        std::uint64_t arraySize = 0;\n")
                    lines.append(f"        if (const std::optional<std::string> sizeError = reader.getArrayFieldSize(\"{f.field_name}\", arraySize); sizeError.has_value()) {{\n")
                    lines.append(f"            errors.add(*sizeError);\n")
                    lines.append(f"        }} else {{\n")
                    lines.append(f"            for (std::uint64_t i = 0; i < arraySize; ++i) {{\n")
                    lines.append(f"                const std::unique_ptr<boxpp::DataReader> elementReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                    lines.append(f"                if (!elementReader) {{\n")
                    lines.append(f"                    continue;\n")
                    lines.append(f"                }}\n")
                    lines.append(f"                const auto [item, itemError] = {elem_validator}::read(*elementReader);\n")
                    lines.append(f"                if (itemError.has_value()) {{\n")
                    lines.append(f"                    return {{nullptr, *itemError}};\n")
                    lines.append(f"                }}\n")
                    lines.append(f"                if (item) {{\n")
                    lines.append(f"                    {camel}.push_back(*item);\n")
                    lines.append(f"                }}\n")
                    lines.append(f"            }}\n")
                    lines.append(f"        }}\n")
                    lines.append(f"    }}\n")
                else:
                    lines.append(f"    {member_type} {camel};\n")
                    lines.append(f"    {{\n")
                    lines.append(f"        std::uint64_t arraySize = 0;\n")
                    lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arraySize);\n")
                    lines.append(f"        if (arraySize > 0) {{\n")
                    lines.append(f"            {camel}.emplace();\n")
                    lines.append(f"            for (std::uint64_t i = 0; i < arraySize; ++i) {{\n")
                    lines.append(f"                const std::unique_ptr<boxpp::DataReader> elementReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                    lines.append(f"                if (!elementReader) {{\n")
                    lines.append(f"                    continue;\n")
                    lines.append(f"                }}\n")
                    lines.append(f"                const auto [item, itemError] = {elem_validator}::read(*elementReader);\n")
                    lines.append(f"                if (itemError.has_value()) {{\n")
                    lines.append(f"                    return {{nullptr, *itemError}};\n")
                    lines.append(f"                }}\n")
                    lines.append(f"                if (item) {{\n")
                    lines.append(f"                    {camel}->push_back(*item);\n")
                    lines.append(f"                }}\n")
                    lines.append(f"            }}\n")
                    lines.append(f"        }}\n")
                    lines.append(f"    }}\n")
            elif _is_enum_array(f):
                lines.extend(_enum_array_from_reader(f, camel))
            else:
                if f.is_external_type and f.external_type_info:
                    ext = f.external_type_info
                    gen_type = ext.gen_type
                    transport_primitive = _get_primitive_type_name(ext.transport_type)
                    reader_method = _get_reader_method_for_cpp_type(transport_primitive)
                    if f.is_required:
                        lines.append(f"    std::vector<{gen_type}> {camel};\n")
                        lines.append(f"    {{\n")
                        lines.append(f"        std::uint64_t arraySize = 0;\n")
                        lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arraySize);\n")
                        lines.append(f"        for (std::uint64_t i = 0; i < arraySize; ++i) {{\n")
                        lines.append(f"            const std::unique_ptr<boxpp::DataReader> elementReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                        lines.append(f"            if (!elementReader) {{\n")
                        lines.append(f"                continue;\n")
                        lines.append(f"            }}\n")
                        lines.append(f"            std::optional<{transport_primitive}> rawValue;\n")
                        lines.append(f"            elementReader->{reader_method}(\"value\", rawValue);\n")
                        wrap_expr = _fill(ext.wrap, "*rawValue")
                        lines.append(f"            if (rawValue.has_value()) {{\n")
                        lines.append(f"                {camel}.push_back({wrap_expr});\n")
                        lines.append(f"            }}\n")
                        lines.append(f"        }}\n")
                        lines.append(f"    }}\n")
                    else:
                        lines.append(f"    {member_type} {camel};\n")
                        lines.append(f"    {{\n")
                        lines.append(f"        std::uint64_t arraySize = 0;\n")
                        lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arraySize);\n")
                        lines.append(f"        if (arraySize > 0) {{\n")
                        lines.append(f"            {camel}.emplace();\n")
                        lines.append(f"            for (std::uint64_t i = 0; i < arraySize; ++i) {{\n")
                        lines.append(f"                const std::unique_ptr<boxpp::DataReader> elementReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                        lines.append(f"                if (!elementReader) {{\n")
                        lines.append(f"                    continue;\n")
                        lines.append(f"                }}\n")
                        lines.append(f"                std::optional<{transport_primitive}> rawValue;\n")
                        lines.append(f"                elementReader->{reader_method}(\"value\", rawValue);\n")
                        wrap_expr = _fill(ext.wrap, "*rawValue")
                        lines.append(f"                if (rawValue.has_value()) {{\n")
                        lines.append(f"                    {camel}->push_back({wrap_expr});\n")
                        lines.append(f"                }}\n")
                        lines.append(f"            }}\n")
                        lines.append(f"        }}\n")
                        lines.append(f"    }}\n")
                else:
                    reader_method = _get_reader_method_for_cpp_type(elem_type)
                    if f.is_required:
                        lines.append(f"    std::vector<{elem_type}> {camel};\n")
                        lines.append(f"    {{\n")
                        lines.append(f"        std::uint64_t arraySize = 0;\n")
                        lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arraySize);\n")
                        lines.append(f"        for (std::uint64_t i = 0; i < arraySize; ++i) {{\n")
                        lines.append(f"            const std::unique_ptr<boxpp::DataReader> elementReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                        lines.append(f"            if (!elementReader) {{\n")
                        lines.append(f"                continue;\n")
                        lines.append(f"            }}\n")
                        lines.append(f"            std::optional<{elem_type}> elementValue;\n")
                        lines.append(f"            elementReader->{reader_method}(\"value\", elementValue);\n")
                        lines.append(f"            if (elementValue.has_value()) {{\n")
                        lines.append(f"                {camel}.push_back(*elementValue);\n")
                        lines.append(f"            }}\n")
                        lines.append(f"        }}\n")
                        lines.append(f"    }}\n")
                    else:
                        lines.append(f"    {member_type} {camel};\n")
                        lines.append(f"    {{\n")
                        lines.append(f"        std::uint64_t arraySize = 0;\n")
                        lines.append(f"        reader.getArrayFieldSize(\"{f.field_name}\", arraySize);\n")
                        lines.append(f"        if (arraySize > 0) {{\n")
                        lines.append(f"            {camel}.emplace();\n")
                        lines.append(f"            for (std::uint64_t i = 0; i < arraySize; ++i) {{\n")
                        lines.append(f"                const std::unique_ptr<boxpp::DataReader> elementReader = reader.getArrayFieldElement(\"{f.field_name}\", i);\n")
                        lines.append(f"                if (!elementReader) {{\n")
                        lines.append(f"                    continue;\n")
                        lines.append(f"                }}\n")
                        lines.append(f"                std::optional<{elem_type}> elementValue;\n")
                        lines.append(f"                elementReader->{reader_method}(\"value\", elementValue);\n")
                        lines.append(f"                if (elementValue.has_value()) {{\n")
                        lines.append(f"                    {camel}->push_back(*elementValue);\n")
                        lines.append(f"                }}\n")
                        lines.append(f"            }}\n")
                        lines.append(f"        }}\n")
                        lines.append(f"    }}\n")
            continue

        # ── Nested model ───────────────────────────────────────────────────
        if f.is_custom_type:
            nested_type = f.type
            nested_validator = f"{nested_type}Validator"
            nested_vars.append(camel)
            if not _holds_optional(f):
                required_nested.append(camel)
            lines.append(f"    std::optional<{nested_type}> {camel};\n")
            lines.append(f"    if (const std::unique_ptr<boxpp::DataReader> nestedReader = reader.getNestedObjectField(\"{f.field_name}\")) {{\n")
            lines.append(f"        const auto [nestedModel, nestedError] = {nested_validator}::read(*nestedReader);\n")
            lines.append(f"        if (nestedError.has_value()) {{\n")
            lines.append(f"            errors.add(*nestedError);\n")
            lines.append(f"        }} else if (nestedModel) {{\n")
            lines.append(f"            {camel} = *nestedModel;\n")
            lines.append(f"        }} else {{\n")
            lines.append(f"            errors.add(\"[{f.field_name}] could not be read\");\n")
            lines.append(f"        }}\n")
            if f.is_required and not f.is_nullable:
                lines.append(f"    }} else {{\n")
                lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
            elif f.is_required:
                # Required and nullable: it may be null, but it must be there.
                lines.append(f"    }} else if (reader.isNullField(\"{f.field_name}\").has_value()) {{\n")
                lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
            lines.append(f"    }}\n\n")
            continue

        # ── Primitive / enum / external ────────────────────────────────────
        member_type = _get_member_type(f)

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
                lines.append(f"    if (const std::optional<std::string> readError = {read_expr}; readError.has_value()) {{\n")
                lines.append(f"        errors.add(*readError);\n")
                lines.append(f"    }}\n")
                lines.append(f"    {member_type} {camel} = std::nullopt;\n")
                lines.extend(_enum_from_raw(f, enum_type, camel_raw, camel))
            else:
                if f.is_nullable:
                    lines.append(f"    if (!reader.isNullField(\"{f.field_name}\").has_value()) {{\n")
                    lines.append(f"        // field is null -- {camel_raw} stays nullopt, that is valid\n")
                    lines.append(f"    }} else if (const std::optional<std::string> readError = {read_expr}; readError.has_value()) {{\n")
                    lines.append(f"        errors.add(*readError);\n")
                    lines.append(f"    }} else if (!{camel_raw}.has_value()) {{\n")
                    lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
                    lines.append(f"    }}\n")
                else:
                    lines.append(f"    if (const std::optional<std::string> readError = {read_expr}; readError.has_value()) {{\n")
                    lines.append(f"        errors.add(*readError);\n")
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
                lines.append(f"    if (const std::optional<std::string> readError = {read_expr}; readError.has_value()) {{\n")
                lines.append(f"        errors.add(*readError);\n")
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
                    lines.append(f"    const {gen_type} {camel} = {wrap_expr};\n")

            elif not f.is_required:
                if f.is_nullable:
                    lines.append(f"    {member_type} {camel};\n")
                    lines.append(f"    if (!reader.isNullField(\"{f.field_name}\").has_value()) {{\n")
                    lines.append(f"        // field is null -- {camel} stays nullopt\n")
                    lines.append(f"    }} else if (const std::optional<std::string> readError = {_build_reader_call(f, camel, 'reader')}; readError.has_value()) {{\n")
                    lines.append(f"        errors.add(*readError);\n")
                    lines.append(f"    }}\n")
                else:
                    lines.append(f"    {member_type} {camel};\n")
                    lines.append(f"    if (const std::optional<std::string> readError = {_build_reader_call(f, camel, 'reader')}; readError.has_value()) {{\n")
                    lines.append(f"        errors.add(*readError);\n")
                    lines.append(f"    }}\n")
            else:
                camel_opt = f"{camel}Opt"
                read_expr = _build_reader_call(f, camel_opt, 'reader')
                lines.append(f"    std::optional<{primitive}> {camel_opt};\n")
                if f.is_nullable:
                    lines.append(f"    if (!reader.isNullField(\"{f.field_name}\").has_value()) {{\n")
                    lines.append(f"        // field is null -- {camel_opt} stays nullopt, that is valid\n")
                    lines.append(f"    }} else if (const std::optional<std::string> readError = {read_expr}; readError.has_value()) {{\n")
                    lines.append(f"        errors.add(*readError);\n")
                    lines.append(f"    }} else if (!{camel_opt}.has_value()) {{\n")
                    lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
                    lines.append(f"    }}\n")
                else:
                    lines.append(f"    if (const std::optional<std::string> readError = {read_expr}; readError.has_value()) {{\n")
                    lines.append(f"        errors.add(*readError);\n")
                    lines.append(f"    }} else if (!{camel_opt}.has_value()) {{\n")
                    lines.append(f"        errors.add(\"[{f.field_name}] is required\");\n")
                    lines.append(f"    }}\n")
                lines.append(f"    const {primitive} {camel} = {camel_opt}.value_or({primitive}{{}});\n")

        lines.append("\n")

    if defn.strict:
        # A settings model: a key it has no field for is a mistake (a misspelt or leftover entry).
        names = [f.field_name for f in defn.consts] + [f.field_name for f in defn.fields]
        known = ", ".join(f'"{n}"' for n in names)
        lines.append(f"    if (const std::optional<std::string> unknown = reader.unknownField({{{known}}}); unknown.has_value()) {{\n")
        lines.append(f"        errors.add(\"[\" + *unknown + \"] is not a field of {model_name} ({', '.join(names)})\");\n")
        lines.append("    }\n")
    for v in required_nested:
        # Absent or unreadable: its error is already in `errors`.
        lines.append(f"    if (!{v}.has_value()) {{\n")
        lines.append("        return {nullptr, errors.str()};\n")
        lines.append("    }\n")
    args = [f"*{v}" if v in required_nested else v for v in arg_vars]
    lines.append(f"    const auto [model, validationError] = createFromMemory({', '.join(args)});\n")
    lines.append("    if (validationError.has_value()) {\n")
    lines.append("        errors.add(*validationError);\n")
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
        lines.append(f"boxpp::WriteResult<> {validator_name}::writeImpl(const {model_name}& model, boxpp::DataWriter& writer) const noexcept\n{{\n")
    elif defn.consts:
        lines.append(f"boxpp::WriteResult<> {validator_name}::writeImpl([[maybe_unused]] const {model_name}& model, boxpp::DataWriter& writer) const noexcept\n{{\n")
    else:
        lines.append(f"boxpp::WriteResult<> {validator_name}::writeImpl([[maybe_unused]] const {model_name}& model, [[maybe_unused]] boxpp::DataWriter& writer) const noexcept\n{{\n")

    if has_writable_fields:
        lines.append("    boxpp::ErrorList errors;\n\n")

    for c in defn.consts:
        value = f"std::string({model_name}::{_const_name(c)})" if _const_is_string(c) else f"{model_name}::{_const_name(c)}"
        lines.append(f"    if (const std::optional<std::string> fieldError = {_build_writer_call(c, value)}) {{\n")
        lines.append(f"        errors.add(*fieldError);\n")
        lines.append("    }\n")

    seen: set = set()
    for f in defn.fields:
        if f.field_name in seen:
            continue
        seen.add(f.field_name)
        if f.is_array or f.is_custom_type:
            continue
        getter = f"model.{camel_case(f.field_name)}()"
        if not f.is_required:
            lines.append(f"    if ({getter}.has_value()) {{\n")
            lines.append(f"        if (const std::optional<std::string> fieldError = {_build_writer_call(f, '*' + getter)}) {{\n")
            lines.append(f"            errors.add(*fieldError);\n")
            lines.append("        }\n")
            lines.append("    }\n")
        else:
            lines.append(f"    if (const std::optional<std::string> fieldError = {_build_writer_call(f, getter)}) {{\n")
            lines.append(f"        errors.add(*fieldError);\n")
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
            lines.append(f"        boxpp::JsonArrayText items;\n")
            lines.append(f"        for (const auto& element : model.{camel_case(fld)}()) {{\n")
            lines.append(f"            const std::optional<std::string> elementError = items.addModel([&element](boxpp::DataWriter& elementWriter) {{ return {elem_validator}::write(element, elementWriter); }});\n")
            lines.append(f"            if (elementError.has_value()) {{\n")
            lines.append(f"                return {{ *elementError }};\n")
            lines.append(f"            }}\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (const std::optional<std::string> fieldError = writer.setRawJsonField(\"{fld}\", items.str())) {{\n")
            lines.append(f"            errors.add(*fieldError);\n")
            lines.append(f"        }}\n")
            lines.append(f"    }}\n")
        else:
            lines.append(f"    if (model.{camel_case(fld)}().has_value()) {{\n")
            lines.append(f"        boxpp::JsonArrayText items;\n")
            lines.append(f"        for (const auto& element : *model.{camel_case(fld)}()) {{\n")
            lines.append(f"            const std::optional<std::string> elementError = items.addModel([&element](boxpp::DataWriter& elementWriter) {{ return {elem_validator}::write(element, elementWriter); }});\n")
            lines.append(f"            if (elementError.has_value()) {{\n")
            lines.append(f"                return {{ *elementError }};\n")
            lines.append(f"            }}\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (const std::optional<std::string> fieldError = writer.setRawJsonField(\"{fld}\", items.str())) {{\n")
            lines.append(f"            errors.add(*fieldError);\n")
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
        # An integer_enum element is written as its number (JsonArrayText::add), a string_enum one
        # as its name.
        elem_expr = (f.external_type_info.unwrap.replace("{value}", "element")
                     if f.is_external_type and f.external_type_info else "element")
        if _is_enum_array(f) and f.type == "string_enum":
            elem_expr = f"std::string({_GENERATED_NS}::toString(element).value_or(\"\"))"
        if f.is_required:
            lines.append(f"    {{\n")
            lines.append(f"        boxpp::JsonArrayText items;\n")
            lines.append(f"        for (const auto& element : model.{camel_case(fld)}()) {{\n")
            lines.append(f"            items.add({elem_expr});\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (const std::optional<std::string> fieldError = writer.setRawJsonField(\"{fld}\", items.str())) {{\n")
            lines.append(f"            errors.add(*fieldError);\n")
            lines.append(f"        }}\n")
            lines.append(f"    }}\n")
        else:
            lines.append(f"    if (model.{camel_case(fld)}().has_value()) {{\n")
            lines.append(f"        boxpp::JsonArrayText items;\n")
            lines.append(f"        for (const auto& element : *model.{camel_case(fld)}()) {{\n")
            lines.append(f"            items.add({elem_expr});\n")
            lines.append(f"        }}\n")
            lines.append(f"        if (const std::optional<std::string> fieldError = writer.setRawJsonField(\"{fld}\", items.str())) {{\n")
            lines.append(f"            errors.add(*fieldError);\n")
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
        if not _holds_optional(f):
            lines.append(f"    {{\n")
            lines.append(f"        const boxpp::WriteResult<std::string> nestedResult = boxpp::writeJsonText([&model](boxpp::DataWriter& nestedWriter) {{ return {obj_validator}::write(model.{camel_case(fld)}(), nestedWriter); }});\n")
        else:
            lines.append(f"    if (model.{camel_case(fld)}().has_value()) {{\n")
            lines.append(f"        const boxpp::WriteResult<std::string> nestedResult = boxpp::writeJsonText([&model](boxpp::DataWriter& nestedWriter) {{ return {obj_validator}::write(*model.{camel_case(fld)}(), nestedWriter); }});\n")
        lines.append(f"        if (nestedResult.error.has_value()) {{\n")
        lines.append(f"            return {{ *nestedResult.error }};\n")
        lines.append(f"        }}\n")
        lines.append(f"        if (!nestedResult.data.has_value()) {{\n")
        lines.append(f"            return {{ std::string(\"[{fld}] no JSON written\") }};\n")
        lines.append(f"        }}\n")
        lines.append(f"        if (const std::optional<std::string> fieldError = writer.setRawJsonField(\"{fld}\", *nestedResult.data)) {{\n")
        lines.append(f"            errors.add(*fieldError);\n")
        lines.append(f"        }}\n")
        if f.is_required and f.is_nullable:
            # Required and nullable: a null one is written as null, so reading it back finds it.
            lines.append(f"    }} else if (const std::optional<std::string> fieldError = writer.setRawJsonField(\"{fld}\", \"null\")) {{\n")
            lines.append(f"        errors.add(*fieldError);\n")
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
    global _derivation_ancestors, _source
    _source = os.path.basename(schema_path)
    _derivation_ancestors = []
    print(f"Parsing schema definition from: {schema_path}")

    data = load_spec(schema_path)
    schema_type = data.get("type")
    if not schema_type:
        raise ModelSpecError(f"{schema_path} is missing a root-level 'type:' field. Every spec must declare its "
                             f"type (e.g. 'type: object', 'type: integer_enum', 'type: string_enum').")

    if schema_type in {"integer_enum", "string_enum"}:
        # The one enum generator (boxpp_codegen/emit/enums.py) writes it.
        write_enum(schema_path, out_dir, _GENERATED_NS)
        return

    if is_derived_model(data, _type_registry):
        # A derived model (`type: <ParentModel>`) is generated from its flattened
        # spec: every inherited field plus its own (see boxpp_codegen/spec/models.py).
        flat = flatten_model(schema_path, _type_registry)
        print(f"Derived model: {' -> '.join(flat.chain)}")
        data = flat.data
        # Every ancestor up the chain, parent first: each gets a to<Ancestor>() upcast.
        step = flat
        while step.parent is not None and step.parent_path is not None:
            ancestor_flat = flatten_model(step.parent_path, _type_registry)
            ancestor_def = _model_from_spec(ancestor_flat.data)
            for f in ancestor_def.fields:
                _resolve_field_refs(f, str(step.parent_path))
            _split_consts(ancestor_def)
            _derivation_ancestors.append((step.parent, ancestor_def))
            step = ancestor_flat
    elif schema_type == "object":
        flatten_model(schema_path, _type_registry)  # the model rules (`unique:`, `const:`, …)
    else:
        print(f"Skipping {schema_path}: type is '{schema_type}', not 'object'. No model generated.")
        return
    check_nesting(schema_path, _type_registry)  # nested models are values: no model contains itself

    obj = _model_from_spec(data)
    print(f"\nGenerating validator for type: {obj.object_name} ({len(obj.fields)} fields)")
    for f in obj.fields:
        _resolve_field_refs(f, schema_path)
    _split_consts(obj)
    name = obj.object_name
    validator_header, validator_templates, validator_impl = _generate_header(obj)
    model_header, model_impl = _generate_object_header(obj)
    for file_name, content in ((f"{name}.hpp", model_header), (f"{name}.cpp", model_impl),
                               (f"{name}Validator.hpp", validator_header),
                               (f"{name}Validator.tpp", validator_templates),
                               (f"{name}Validator.cpp", validator_impl)):
        path = os.path.join(out_dir, file_name)
        write_file(path, _in_model_namespace(content))
        print(f"  ✓ Generated: {path}")


def _in_model_namespace(content: str) -> str:
    """A generated file's code inside `namespace <_MODEL_NS>`: everything after its leading banner,
    pragma and includes, and before a trailing include (the validator's .tpp), which stay outside.
    Unchanged without a model namespace."""
    if not _MODEL_NS:
        return content
    lines = content.split("\n")
    start = 0
    while start < len(lines) and (lines[start].startswith(("//", "#")) or not lines[start].strip()):
        start += 1
    end = len(lines)
    while end > start and (lines[end - 1].startswith("#include") or not lines[end - 1].strip()):
        end -= 1
    return "\n".join(lines[:start] + [f"namespace {_MODEL_NS}", "{", ""] + lines[start:end]
                     + ["", f"}} // namespace {_MODEL_NS}", ""] + lines[end:])


def run(spec: str, out_dir: str, namespace: str = "boxpp", model_namespace: str = "", strict: bool = False) -> None:
    """Generate one model (or enum) spec into out_dir; the models in `model_namespace` when given, refusing
    unknown keys when `strict`."""
    global _type_registry, _GENERATED_NS, _MODEL_NS, _STRICT
    _GENERATED_NS = namespace
    _MODEL_NS = model_namespace
    _STRICT = strict
    # Types visible to this spec: boxpp's (spec/types in boxpp), the project's
    # spec/types (found walking up from the schema), legacy `type: external` specs.
    _type_registry = load_registry_or_exit(str(spec))
    _generate_from_file(str(spec), str(out_dir))
