#!/usr/bin/env python3

"""Generate .proto files from YAML model specifications.

This tool converts boxpp YAML model specs to Protocol Buffer .proto files,
which can then be compiled with protoc to generate C++ protobuf message classes.

Usage:
    proto_code_generator.py <schema.yaml> <output_dir> [--package <pkg> | --namespace <ns>] [--syntax proto2|proto3]
                           [--spec-dir <dir>] [--emit-refs]

Example:
    python3 proto_code_generator.py Balance.yaml generated/models/
    
This will generate:
    generated/models/Balance.proto
"""

from __future__ import annotations

__version__ = "1.0"

import os
import sys
import re
from dataclasses import dataclass, field
from typing import List, Optional, Tuple, Set
from pathlib import Path

from boxpp_types import TypeRegistry, TypeSpecError, load_registry_or_exit
from boxpp_models import flatten_model, is_derived_model, render_yaml

# Derived types (spec/types, boxpp's uuid/base64/timestamp/ms, legacy externals)
# travel as their root primitive; loaded in main() for the spec being generated.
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


def _is_primitive_type(type_name: str) -> bool:
    """Check if a type is a primitive boxpp/proto type.
    
    Handles array/map types by extracting the element type.
    Examples: 'string' -> True, 'array<string>' -> True, 'array<Address>' -> False
    """
    # Strip array/map wrappers to get the base type
    base_type = type_name
    if '<' in type_name:
        # Extract inner type from array<T> or map<K,V>
        start = type_name.index('<') + 1
        end = type_name.rindex('>')
        inner = type_name[start:end].strip()
        # For maps, check the value type (after comma)
        if ',' in inner:
            base_type = inner.split(',')[1].strip()
        else:
            base_type = inner
    
    # Include both boxpp types (bool, boolean, i32, etc.) and proto types
    primitives = {
        'i8', 'i16', 'i32', 'i64', 'u8', 'u16', 'u32', 'u64', 
        'f32', 'f64', 'bool', 'boolean', 'string', 'uuid', 'object',
        # Protobuf native types
        'int32', 'int64', 'uint32', 'uint64', 'sint32', 'sint64',
        'fixed32', 'fixed64', 'sfixed32', 'sfixed64',
        'float', 'double', 'bytes'
    }
    return base_type in primitives or base_type in _type_registry


# ------------------------ YAML parsing utilities ----------------------

def _trim(s: str) -> str:
    return s.strip(" \t\r\n")


def _indent(line: str) -> int:
    i = 0
    while i < len(line) and line[i] == " ":
        i += 1
    return i


def _extract_yaml_value(line: str) -> str:
    colon = line.find(":")
    if colon == -1:
        return ""
    return _trim(line[colon + 1:])


def parse_yaml_to_message(yaml_content: str) -> MessageDefinition:
    """Parse YAML content into a MessageDefinition."""
    lines = yaml_content.splitlines()
    
    message = MessageDefinition(name="", description="")
    current_field: Optional[FieldDefinition] = None
    required_fields: List[str] = []
    
    in_properties = False
    in_required = False
    base_indent = 0
    
    for line in lines:
        stripped = _trim(line)
        if not stripped or stripped.startswith('#'):
            continue
            
        indent = _indent(line)
        
        # Parse message name (only at root level)
        if indent == 0 and stripped.startswith('name:'):
            message.name = _extract_yaml_value(line)
            continue
            
        # Parse description
        if stripped.startswith('description:') and not in_properties:
            message.description = _extract_yaml_value(line)
            continue
            
        # Parse properties section
        if stripped == 'properties:' and indent == 0:
            in_properties = True
            base_indent = indent + 2
            continue
            
        # Parse required section
        if stripped == 'required:' and indent == 0:
            in_required = True
            in_properties = False
            continue
            
        # Parse required field names
        if in_required and stripped.startswith('-'):
            field_name = stripped[1:].strip()
            required_fields.append(field_name)
            continue
            
        # Inside properties - new field at base level
        if in_properties and indent == base_indent and ':' in stripped:
            # Save previous field
            if current_field:
                message.fields.append(current_field)
            
            # Start new field
            field_name = stripped.split(':')[0].strip()
            current_field = FieldDefinition(name=field_name, type='string')
            continue
            
        if current_field and in_properties:
            # Parse field type
            if stripped.startswith('type:') and indent == base_indent + 2:
                field_type = _extract_yaml_value(line)
                # Handle optional<type> syntax - strip optional wrapper
                if field_type.startswith('optional<') and field_type.endswith('>'):
                    # Find matching closing bracket
                    depth = 1
                    start_idx = 9  # len("optional<")
                    for i in range(start_idx, len(field_type)):
                        if field_type[i] == '<':
                            depth += 1
                        elif field_type[i] == '>':
                            depth -= 1
                            if depth == 0:
                                field_type = field_type[start_idx:i]
                                break

                # Reject bare 'array' without element type
                if field_type == 'array':
                    print(f"ERROR: field '{current_field.name}' uses bare 'type: array'. "
                          f"Use array<T> notation instead (e.g. array<i64>, array<MyModel>).", file=sys.stderr)
                    sys.exit(1)

                # Reject inline nested objects
                if field_type == 'object':
                    print(f"ERROR: field '{current_field.name}' uses 'type: object'. "
                          f"Inline nested objects are not supported. "
                          f"Extract the object into its own YAML model file and reference it by name.", file=sys.stderr)
                    sys.exit(1)

                if field_type.startswith('array<') and field_type.endswith('>'):
                    # Handle array<Type> syntax
                    current_field.is_array = True
                    # Extract element type with proper bracket matching
                    depth = 1
                    start_idx = 6  # len("array<")
                    for i in range(start_idx, len(field_type)):
                        if field_type[i] == '<':
                            depth += 1
                        elif field_type[i] == '>':
                            depth -= 1
                            if depth == 0:
                                current_field.type = field_type[start_idx:i].strip()
                                break
                else:
                    current_field.type = field_type
                continue

            # Parse reference to another model/message
            if stripped.startswith('ref:') and indent == base_indent + 2:
                ref_name = _extract_yaml_value(line)
                current_field.ref = ref_name
                current_field.type = ref_name
                continue
                
            # Parse a pinned protobuf field number
            if stripped.startswith('protoNumber:') and indent == base_indent + 2:
                current_field.number = int(_extract_yaml_value(line))
                continue

            # Parse field description
            if stripped.startswith('description:') and indent == base_indent + 2:
                current_field.description = _extract_yaml_value(line)
                continue
    
    # Save last field
    if current_field:
        message.fields.append(current_field)
    
    # Mark required fields
    for field in message.fields:
        if field.name in required_fields:
            field.is_required = True
    
    return message


# ------------------------ Proto generation ----------------------------

def generate_proto_content(message: MessageDefinition, package_name: str = "boxpp.service") -> str:
    """Generate .proto file content from MessageDefinition."""
    
    lines = []
    lines.append(f'// Auto-generated by proto_code_generator v{__version__} — DO NOT EDIT')
    lines.append('syntax = "proto3";')
    lines.append('')
    lines.append(f'package {package_name};')
    lines.append('')
    
    if message.description:
        lines.append(f'// {message.description}')
    
    # Generate main message
    lines.append(f'message {message.name} {{')
    
    for idx, field in enumerate(message.fields, start=1):
        if field.description:
            lines.append(f'  // {field.description}')
        
        proto_type = map_boxpp_type_to_proto(field.type)
        
        if field.is_array:
            lines.append(f'  repeated {proto_type} {field.name} = {field.number or idx};')
        else:
            lines.append(f'  {proto_type} {field.name} = {field.number or idx};')
    
    lines.append('}')
    lines.append('')
    
    return '\n'.join(lines)


def _parse_args(argv: List[str]) -> Tuple[str, str, str, str, bool]:
    """Parse CLI args.

    Returns: (schema_path, output_dir, package_name, syntax, emit_refs)
    """
    if len(argv) < 3:
        raise ValueError("Usage: proto_code_generator.py <schema.yaml> <output_dir> [--package <pkg> | --namespace <ns>] [--syntax proto2|proto3] [--spec-dir <dir>] [--emit-refs]")

    schema_path = argv[1]
    output_dir = argv[2]

    package_name = "boxpp.service"
    syntax = "proto3"
    emit_refs = False

    i = 3
    while i < len(argv):
        arg = argv[i]
        if arg == "--package":
            if i + 1 >= len(argv):
                raise ValueError("--package requires a value")
            package_name = argv[i + 1]
            i += 2
            continue
        if arg.startswith("--namespace=") or arg == "--namespace":
            # The project's C++ namespace for generated code: messages go into
            # package <ns>.service (C++: <ns>::service::<Message>).
            if arg == "--namespace":
                if i + 1 >= len(argv):
                    raise ValueError("--namespace requires a value")
                ns = argv[i + 1]
                i += 2
            else:
                ns = arg.split("=", 1)[1]
                i += 1
            package_name = ns.replace("::", ".") + ".service"
            continue
        if arg == "--syntax":
            if i + 1 >= len(argv):
                raise ValueError("--syntax requires a value")
            syntax = argv[i + 1]
            i += 2
            continue
        if arg == "--emit-refs":
            emit_refs = True
            i += 1
            continue
        # --spec-dir is accepted for backwards/forward compatibility; ref
        # emission relies on it, but callers may also choose to generate
        # referenced models separately.
        if arg == "--spec-dir":
            # Consume but ignore here; main() will read it.
            i += 2
            continue

        raise ValueError(f"Unknown argument: {arg}")

    if syntax not in {"proto2", "proto3"}:
        raise ValueError("--syntax must be 'proto2' or 'proto3'")

    return schema_path, output_dir, package_name, syntax, emit_refs


def _get_spec_dir(argv: List[str]) -> Optional[str]:
    i = 3
    while i < len(argv):
        if argv[i] == "--spec-dir":
            if i + 1 >= len(argv):
                raise ValueError("--spec-dir requires a value")
            return argv[i + 1]
        i += 1
    return None


def _load_message_from_spec_dir(message_name: str, spec_dir: str) -> MessageDefinition:
    candidate = Path(spec_dir) / f"{message_name}.yaml"
    if not candidate.exists():
        raise FileNotFoundError(f"Could not resolve ref '{message_name}' under spec dir: {candidate}")
    with open(candidate, 'r', encoding='utf-8') as f:
        return parse_yaml_to_message(f.read())


def _collect_ref_names(message: MessageDefinition) -> List[str]:
    refs: List[str] = []
    for f in message.fields:
        if f.ref:
            refs.append(f.ref)
    return refs


def generate_proto_file_content(
    primary: MessageDefinition,
    *,
    package_name: str,
    syntax: str,
    referenced: Optional[List[MessageDefinition]] = None,
) -> str:
    """Generate a complete .proto file for one primary message plus optional referenced messages."""
    messages: List[MessageDefinition] = []
    if referenced:
        messages.extend(referenced)
    messages.append(primary)

    message_names = {m.name for m in messages}
    
    # Helper to extract element type from array/map types
    def extract_element_type(type_str: str) -> str:
        """Extract Address from array<Address> or map<k,Address>."""
        if '<' in type_str:
            start = type_str.index('<') + 1
            end = type_str.rindex('>')
            inner = type_str[start:end].strip()
            # For maps, return the value type (after comma)
            if ',' in inner:
                return inner.split(',')[1].strip()
            return inner
        return type_str
    
    # Collect all external refs (types that are not in this file and not primitives)
    # Import message types that are referenced but not defined in this file
    external_refs: Set[str] = set()
    for message in messages:
        for field in message.fields:
            types_to_check = []
            
            # Collect types that might need importing
            if field.ref:
                types_to_check.append(field.ref)
            if field.type:
                # Also check field.type for inline array<Type> notation
                types_to_check.append(field.type)
            
            for type_str in types_to_check:
                # Extract element type from array<Type> or map<K,Type>
                element_type = extract_element_type(type_str)
                
                # Import if: not in this file, not a primitive, and has angle brackets (ref syntax)
                # Skip enum types (simple names without refs like UserStatus, UserRole)
                if (element_type not in message_names and 
                    not _is_primitive_type(element_type) and
                    ('<' in type_str or field.ref)):  # Only import if array/map syntax or explicit ref
                    external_refs.add(element_type)

    lines: List[str] = []
    lines.append(f'syntax = "{syntax}";')
    lines.append('')
    lines.append(f'package {package_name};')
    lines.append('')
    
    # Add import statements for external references
    for ref in sorted(external_refs):
        lines.append(f'import "{ref}.proto";')
    if external_refs:
        lines.append('')

    for message in messages:
        if message.description:
            lines.append(f'// {message.description}')

        lines.append(f'message {message.name} {{')
        for idx, field in enumerate(message.fields, start=1):
            if field.description:
                lines.append(f'  // {field.description}')

            if field.ref or field.type in message_names:
                proto_type = field.type
            else:
                proto_type = map_boxpp_type_to_proto(field.type)

            if field.is_array:
                lines.append(f'  repeated {proto_type} {field.name} = {field.number or idx};')
            else:
                label = "optional " if syntax == "proto2" else ""
                lines.append(f'  {label}{proto_type} {field.name} = {field.number or idx};')
        lines.append('}')
        lines.append('')

    return '\n'.join(lines)


def main(args: List[str]) -> int:
    """Main entry point."""
    try:
        schema_path, output_dir, package_name, syntax, emit_refs = _parse_args(args)
        spec_dir = _get_spec_dir(args)
    except Exception as e:
        print(str(e), file=sys.stderr)
        return 1
    
    if not os.path.exists(schema_path):
        print(f"Error: Schema file not found: {schema_path}", file=sys.stderr)
        return 1
    
    global _type_registry
    _type_registry = load_registry_or_exit(schema_path)

    # Read YAML file
    with open(schema_path, 'r', encoding='utf-8') as f:
        yaml_content = f.read()

    # A derived model (`type: <ParentModel>`) is generated from its flattened
    # spec; its fields carry protoNumber: (see tools/boxpp_models.py).
    try:
        import yaml as _yaml
        _data = _yaml.safe_load(yaml_content)
    except Exception:
        _data = None
    if isinstance(_data, dict) and is_derived_model(_data, _type_registry):
        try:
            yaml_content = render_yaml(flatten_model(schema_path, _type_registry).data)
        except TypeSpecError as exc:
            print(f"ERROR: {exc}", file=sys.stderr)
            return 1
    
    # Verify schema declares type: object before generating proto
    schema_type = ""
    for _line in yaml_content.splitlines():
        _stripped = _line.strip()
        if _stripped.startswith("type:") and not _line[0].isspace():
            schema_type = _stripped[5:].strip()
            break
    if not schema_type:
        print(f"ERROR: {schema_path} is missing a root-level 'type:' field.\n"
              f"  Every spec must declare its type (e.g. 'type: object').", file=sys.stderr)
        return 1
    if schema_type != "object":
        print(f"Skipping {schema_path}: type is '{schema_type}', not 'object'. No proto generated.")
        return 0

    # Parse YAML to message definition
    message = parse_yaml_to_message(yaml_content)
    
    if not message.name:
        print(f"Error: Could not find 'name' field in {schema_path}", file=sys.stderr)
        return 1
    
    print(f"Generating protobuf for: {message.name}")

    referenced_messages: List[MessageDefinition] = []
    if emit_refs:
        if not spec_dir:
            print("Error: --emit-refs requires --spec-dir so refs can be resolved", file=sys.stderr)
            return 1
        seen: Set[str] = set()
        stack = _collect_ref_names(message)
        while stack:
            ref_name = stack.pop()
            if ref_name in seen:
                continue
            seen.add(ref_name)
            ref_msg = _load_message_from_spec_dir(ref_name, spec_dir)
            if not ref_msg.name:
                print(f"Error: Could not find 'name' field in {ref_name}.yaml", file=sys.stderr)
                return 1
            referenced_messages.append(ref_msg)
            stack.extend(_collect_ref_names(ref_msg))

        # Deterministic ordering
        referenced_messages.sort(key=lambda m: m.name)

    # Generate .proto content
    proto_content = generate_proto_file_content(
        message,
        package_name=package_name,
        syntax=syntax,
        referenced=referenced_messages,
    )
    
    # Create output directory
    os.makedirs(output_dir, exist_ok=True)
    
    # Write .proto file (preserve case from model name)
    proto_filename = f"{message.name}.proto"
    proto_path = os.path.join(output_dir, proto_filename)
    
    with open(proto_path, 'w', encoding='utf-8') as f:
        f.write(proto_content)
    
    print(f"Generated: {proto_path}")
    
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
