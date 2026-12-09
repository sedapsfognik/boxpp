"""`<Model>.proto` from a model spec, for protoc to turn into C++ messages.

    boxpp proto <spec.yaml>... -o <dir> [--namespace <ns> | --package <pkg>] [--syntax proto2|proto3]

A field whose type is another model becomes that message, imported from
<Model>.proto next to this one; an integer_enum travels as int32, a string_enum
as string.
"""

from __future__ import annotations


import os
import sys
import re
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple, Set
from pathlib import Path

from boxpp_codegen.common import layout
from boxpp_codegen.common.output import banner, write_file
from boxpp_codegen.spec.types import TypeRegistry, TypeSpecError, load_registry_or_exit
from boxpp_codegen.spec.models import ModelSpecError, find_spec_root, flatten_model, index_models, is_derived_model, load_spec
from boxpp_codegen.spec.enums import find_enum_spec

# Derived types (spec/types, boxpp's uuid/base64/timestamp/ms, legacy externals)
# travel as their root primitive; loaded in run() for the spec being generated.
_type_registry: TypeRegistry = TypeRegistry()


# ----------------------------- Data model -----------------------------

@dataclass
class FieldDefinition:
    name: str
    type: str
    is_array: bool = False
    is_required: bool = False
    description: str = ""
    number: Optional[int] = None  # protoNumber: — set for derived models (stable per derivation level)
    ref: Optional[str] = None


@dataclass
class MessageDefinition:
    name: str
    description: str = ""
    fields: List[FieldDefinition] = field(default_factory=list)


# --------------------------- Type mapping ----------------------------

# Set by run(): the spec being generated, and every model of its protocol by name.
_schema_path = ""
_model_index: Dict[str, Path] = {}


def _field_proto_type(type_name: str) -> Tuple[str, Optional[str]]:
    """(proto type, the model it imports) of a field's (element) type.

    A model is its own message, imported from <Model>.proto: one in the same
    folder, or a shared one in the models root (spec/models/<Model>.yaml, e.g.
    Funds used by requests/), which protoc finds through its second
    --proto_path. An integer_enum travels as int32, a string_enum as string;
    anything else maps through its root primitive.
    """
    if type_name in _model_index and type_name not in _type_registry:
        here   = Path(_schema_path).resolve().parent
        folder = _model_index[type_name].resolve().parent
        if folder != here and folder.name != "models":
            raise ValueError(f"{_schema_path}: field type {type_name} is a model in another folder "
                             f"({_model_index[type_name]}); protobuf messages can only use models "
                             f"from their own folder or the models root")
        return type_name, type_name
    enum = find_enum_spec(type_name, _schema_path)
    if enum:
        return ("int32" if enum[0] == "integer_enum" else "string"), None
    if type_name in _type_registry or type_name in _PROTO_PRIMITIVES:
        return map_boxpp_type_to_proto(type_name), None
    raise ValueError(f"{_schema_path}: field type {type_name} is not a primitive, type, enum or model")


_PROTO_PRIMITIVES = {'i8', 'i16', 'i32', 'i64', 'u8', 'u16', 'u32', 'u64', 'f32', 'f64', 'bool', 'boolean',
                     'string', 'json'}


def map_boxpp_type_to_proto(boxpp_type: str) -> str:
    """Map boxpp types to protobuf types."""
    if boxpp_type in _type_registry:
        boxpp_type = _type_registry.get(boxpp_type).root
    type_map = {
        'i8': 'int32',
        'i16': 'int32',
        'i32': 'int32',
        'i64': 'int64',
        'u8': 'uint32',
        'u16': 'uint32',
        'u32': 'uint32',
        'u64': 'uint64',
        'f32': 'float',
        'f64': 'double',
        'bool': 'bool',
        'boolean': 'bool',
        'string': 'string',
        'uuid': 'string',  # UUIDs as strings in protobuf
    }
    return type_map.get(boxpp_type, 'string')

# ------------------------ Reading the model spec ------------------------

def _text(value) -> str:
    """A description as one line (YAML block scalars fold into it)."""
    return " ".join(str(value).split()) if value is not None else ""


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


def message_from_spec(data: Dict) -> MessageDefinition:
    """A model spec (flattened, if derived) as a protobuf message."""
    message = MessageDefinition(name=str(data.get("name") or ""), description=_text(data.get("description")))
    required = set(data.get("required") or [])     # legacy proto2 `required:` list
    for name, props in (data.get("properties") or {}).items():
        props = props if isinstance(props, dict) else {}
        f = FieldDefinition(name=str(name), type="string", is_required=name in required,
                            description=_text(props.get("description")))
        field_type = str(props.get("type", "string")).strip()
        field_type = _unwrap(field_type, "optional") or field_type
        if field_type == "array":
            raise ValueError(f"field '{name}' uses bare 'type: array'. "
                             f"Use array<T> notation instead (e.g. array<i64>, array<MyModel>).")
        if field_type == "object":
            raise ValueError(f"field '{name}' uses 'type: object'. Inline nested objects are not supported. "
                             f"Extract the object into its own YAML model file and reference it by name.")
        element = _unwrap(field_type, "array")
        f.is_array = element is not None
        f.type = element if element is not None else field_type
        if props.get("ref"):
            f.ref = f.type = str(props["ref"])
        if props.get("protoNumber") is not None:
            f.number = int(props["protoNumber"])
        message.fields.append(f)
    return message


# ------------------------ Proto generation ----------------------------


def generate_proto_file_content(
    primary: MessageDefinition,
    *,
    package_name: str,
    syntax: str,
    source: str = "",
    referenced: Optional[List[MessageDefinition]] = None,
) -> str:
    """Generate a complete .proto file for one primary message plus optional referenced messages."""
    messages: List[MessageDefinition] = []
    if referenced:
        messages.extend(referenced)
    messages.append(primary)

    message_names = {m.name for m in messages}

    # Each field's proto type, and the other messages' files to import.
    proto_types: Dict[Tuple[str, str], str] = {}
    external_refs: Set[str] = set()
    for message in messages:
        for field in message.fields:
            if field.ref or field.type in message_names:
                proto_type, imported = (field.ref or field.type), None
                if proto_type not in message_names:
                    imported = proto_type
            else:
                proto_type, imported = _field_proto_type(field.type)
            proto_types[(message.name, field.name)] = proto_type
            if imported:
                external_refs.add(imported)

    lines: List[str] = []
    lines.append(banner("proto", source or f"{primary.name}.yaml"))
    lines.append(f'syntax = "{syntax}";')
    lines.append('')
    lines.append(f'package {package_name};')
    lines.append('')
    
    # Add import statements for external references
    for ref in sorted(external_refs):
        lines.append(f'import "{_import_path(ref)}.proto";')
    if external_refs:
        lines.append('')

    for message in messages:
        if message.description:
            lines.append(f'// {message.description}')

        lines.append(f'message {message.name} {{')
        for idx, field in enumerate(message.fields, start=1):
            if field.description:
                lines.append(f'  // {field.description}')

            proto_type = proto_types[(message.name, field.name)]

            if field.is_array:
                lines.append(f'  repeated {proto_type} {field.name} = {field.number or idx};')
            else:
                label = "optional " if syntax == "proto2" else ""
                lines.append(f'  {label}{proto_type} {field.name} = {field.number or idx};')
        lines.append('}')
        lines.append('')

    return '\n'.join(lines)


def _import_path(model: str) -> str:
    """How a .proto imports another model's: by its name, found through protoc's --proto_path
    folders; with --protocol, by its path under the protocol's include root
    (<protocol>/models/<Model>), the name protoc registers it under, so two protocols'
    Funds.proto never clash in protobuf's global descriptor pool."""
    if not layout.per_protocol():
        return model
    where = layout.model_location(find_spec_root(Path(_schema_path)), model) or f"models/{model}"
    return f"{layout.protocol()}/{where}"


def run(spec: str, out_dir: str, package: Optional[str] = None, namespace: Optional[str] = None,
        syntax: str = "proto3") -> None:
    """<Model>.proto for one model spec. The package is `package`, else `<namespace>.service`
    (C++: <ns>::service::<Message>), else boxpp.service."""
    global _type_registry, _schema_path, _model_index
    if syntax not in {"proto2", "proto3"}:
        raise ValueError("--syntax must be 'proto2' or 'proto3'")
    package_name = package or (namespace.replace("::", ".") + ".service" if namespace else "boxpp.service")
    schema_path = str(spec)
    _type_registry = load_registry_or_exit(schema_path)
    _schema_path = schema_path
    _model_index = index_models(find_spec_root(Path(schema_path)), _type_registry)

    data = load_spec(schema_path)
    if not data.get("type"):
        raise ModelSpecError(f"{schema_path} is missing a root-level 'type:' field. Every spec must declare its "
                             f"type (e.g. 'type: object').")
    if is_derived_model(data, _type_registry):
        # A derived model (`type: <ParentModel>`) is generated from its flattened
        # spec; its fields carry protoNumber: (see boxpp_codegen/spec/models.py).
        data = flatten_model(schema_path, _type_registry).data
    elif data["type"] != "object":
        print(f"Skipping {schema_path}: type is '{data['type']}', not 'object'. No proto generated.")
        return
    message = message_from_spec(data)
    if not message.name:
        raise ModelSpecError(f"{schema_path}: a model spec has a `name:`")
    proto_path = os.path.join(str(out_dir), f"{message.name}.proto")
    write_file(proto_path, generate_proto_file_content(message, package_name=package_name, syntax=syntax,
                                                       source=os.path.basename(schema_path)))
    print(f"Generated: {proto_path}")
