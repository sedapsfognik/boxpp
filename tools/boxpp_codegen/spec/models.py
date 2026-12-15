"""Model derivation — a model that names another model as its parent.

    # spec/models/Note.yaml
    name: Note
    type: CreateNoteRequest        # the parent model: its fields are inherited
    properties:
      id: NoteId                   # a new field: `name: Type` is short for `name: {type: Type}`
      text:                        # an inherited field, narrowed
        maxLength: 512

Rules (every Note must be a valid CreateNoteRequest, so a derived model may
only narrow what it inherits):
  - new fields are added after the inherited ones;
  - an inherited field may tighten `minimum`/`maximum`/`minLength`/`maxLength`,
    add a `pattern` (all patterns must match), add values to `except: [..]`
    (an integer field's excluded values; inherited ones are kept), go from
    `optional<T>` to `T`,
    from `nullable: true` to false, keep a subset of inline `enum` values, and
    replace its type by a type derived from it (u64 → NoteId, id → NoteId);
  - it may not remove a field, widen anything, change a field between array and
    non-array, or change a nested model / enum type;
  - descriptions and examples may be overridden freely;
  - an inherited integer or string field may be fixed with `const:` — the
    tightest narrowing there is; the generated class has
    `static constexpr kField = …` instead of a member.

A family of messages: a model declares an integer or string field
`unique: override` (e.g. `type_id: {type: u32, unique: override}` for WebSocket,
`command: {type: string, unique: override}` for a Telegram bot) and every model
derived from it overrides that field with its own `const:` — no two the same
within the family (checked where the family is used, see
spec/service.py, message_types()).

The generators see the flattened model (`flatten_model()`): an ordinary
`type: object` spec. Protobuf numbers stay stable under derivation: the root
model's fields are numbered 1, 2, … (at most 99), and each derivation level
numbers its own new fields from the next hundred (101…, 201…), so adding a field
to a parent never renumbers its children. A property may pin its number with
`protoNumber:`.
"""

from __future__ import annotations

import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import yaml

from .types import INTEGER_PRIMITIVES, PRIMITIVE_CPP, TypeRegistry, TypeSpecError, combine_patterns

# Root `type:` values that are spec kinds, not a parent model.
SPEC_KINDS = {"object", "string_enum", "integer_enum", "external", "service"}

_NARROW_UP = ("minimum", "minLength")      # a child may only raise these
_NARROW_DOWN = ("maximum", "maxLength")    # a child may only lower these
_LEVEL_STEP = 100


class ModelSpecError(TypeSpecError):
    """A derived model breaks a derivation rule."""


@dataclass
class FlatModel:
    name: str
    parent: Optional[str]                  # direct parent model, None for a root model
    parent_path: Optional[Path]
    chain: List[str]                       # [self, parent, …, root model]
    data: Dict                             # flattened spec: type: object, merged properties
    inherited: List[str] = field(default_factory=list)   # fields that come from the parent


# ----------------------------------------------------------------------------
# Finding specs
# ----------------------------------------------------------------------------


def load_spec(path: Path) -> Dict:
    """A spec file as a mapping, with its properties in the long form (see normalize_properties).
    `<service spec>.yaml#settings` is the service's generated settings model (spec/settings.py)."""
    from boxpp_codegen.spec.settings import is_settings_path, load_settings_base
    if is_settings_path(path):
        data = load_settings_base(path)
        normalize_properties(data, str(path))
        return data
    data = yaml.safe_load(Path(path).read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        return {}
    normalize_properties(data, str(path))
    return data


def normalize_properties(data: Dict, where: str) -> None:
    """Turns every property into a mapping, in place, so no generator sees the short form.

    `name: Type` is `name: {type: Type}`; an empty `name:` is `name: {}` (an inherited field taken as
    it is). Anything else must already be a mapping.
    """
    props = data.get("properties")
    if not isinstance(props, dict):
        return
    for fname, value in props.items():
        if value is None:
            props[fname] = {}
        elif isinstance(value, str):
            if not value.strip():
                raise ModelSpecError(f"{where}: field '{fname}' has an empty type")
            props[fname] = {"type": value.strip()}
        elif not isinstance(value, dict):
            raise ModelSpecError(f"{where}: field '{fname}' must be a type name (`{fname}: Type`) or a mapping, "
                                 f"not {value!r}")


def is_derived_model(data: Dict, registry: Optional[TypeRegistry] = None) -> bool:
    """A model spec whose root `type:` is another model's name.

    With `properties:` it is always a derived model. Without (a model that adds
    no fields, e.g. `CreateNoteRequest: type: NoteContent`) it is one when its
    parent is not a type — `NoteId: type: id` or a header spec
    `X-Request-Id: type: uuid` are types, not models. Without a registry only
    specs with `properties:` are recognised.
    """
    t = str(data.get("type", "")).strip()
    if not t or t in SPEC_KINDS or t in PRIMITIVE_CPP:
        return False
    if isinstance(data.get("properties"), dict):
        return True
    return "properties" not in data and registry is not None and registry.get(t) is None


def find_spec_root(path: Path) -> Path:
    """The protocol's spec/ folder: the closest ancestor that has a models/ folder."""
    d = Path(path).resolve().parent
    for _ in range(5):
        if (d / "models").is_dir():
            return d
        if d.parent == d:
            break
        d = d.parent
    return Path(path).resolve().parent


_INDEX_CACHE: Dict[Tuple, Dict[str, Path]] = {}


def index_models(spec_root: Path, registry: Optional[TypeRegistry] = None) -> Dict[str, Path]:
    """Model name → spec file, for every object or derived model under spec_root.

    One `boxpp models` call indexes the same folder for every spec it generates, so the result is
    kept for as long as no file under it changes (the key holds every file's size and mtime)."""
    files = [p for p in sorted(spec_root.rglob("*.yaml")) if "generated" not in p.parts]
    stats = []
    for p in files:
        st = p.stat()
        stats.append((str(p), st.st_mtime_ns, st.st_size))
    key = (str(spec_root), registry is None, tuple(stats))
    if key not in _INDEX_CACHE:
        _INDEX_CACHE[key] = _index_models(files, registry)
    return dict(_INDEX_CACHE[key])


def _index_models(files: List[Path], registry: Optional[TypeRegistry]) -> Dict[str, Path]:
    index: Dict[str, Path] = {}
    for p in files:
        try:
            data = load_spec(p)
        except Exception:  # noqa: BLE001 — not every YAML under spec/ is ours to judge
            continue
        name = data.get("name")
        if not name:
            continue
        if data.get("type") == "object" or is_derived_model(data, registry):
            index.setdefault(str(name), p)
        elif data.get("type") == "service" and data.get("resources") is not None:
            # A service's generated settings model, read from its spec (spec/settings.py).
            from boxpp_codegen.spec.settings import settings_base_name, settings_path
            index.setdefault(settings_base_name(str(name)), settings_path(p))
    return index


# ----------------------------------------------------------------------------
# Field types
# ----------------------------------------------------------------------------


def parse_field_type(t: str) -> Tuple[bool, bool, str]:
    """'optional<array<X>>' → (optional, array, base)."""
    t = t.strip()
    optional = array = False
    m = re.fullmatch(r"optional<(.+)>", t)
    if m:
        optional, t = True, m.group(1).strip()
    m = re.fullmatch(r"array<(.+)>", t)
    if m:
        array, t = True, m.group(1).strip()
    return optional, array, t


def _normalize_primitive(t: str) -> str:
    return "bool" if t == "boolean" else t


def _base_narrows(parent: str, child: str, registry: TypeRegistry) -> bool:
    parent, child = _normalize_primitive(parent), _normalize_primitive(child)
    if parent == child:
        return True
    t = registry.get(child)
    return t is not None and parent in [_normalize_primitive(c) for c in t.chain]


# ----------------------------------------------------------------------------
# Flattening
# ----------------------------------------------------------------------------


UNIQUE_OVERRIDE = "override"
# Every generated model has fields() (its values as a Fields struct), so no field takes the name.
RESERVED_FIELD = "fields"


def const_kind(props: Dict) -> Optional[str]:
    """"integer" / "string" for a field that can be `const:` / `unique: override`
    (required, non-array, an integer primitive or `string`); None otherwise."""
    optional, array, base = parse_field_type(str(props.get("type", "string")))
    if optional or array:
        return None
    if base in INTEGER_PRIMITIVES:
        return "integer"
    return "string" if base == "string" else None


_CONST_FIELD = "a required integer (u32, i64, …) or string field"


def _check_const(name: str, value, props: Dict, where: str) -> None:
    kind = const_kind(props)
    if kind is None:
        raise ModelSpecError(f"{where}: field '{name}' `const:` needs {_CONST_FIELD}, "
                             f"not {props.get('type', 'string')}")
    if kind == "integer":
        if isinstance(value, bool) or not isinstance(value, int):
            raise ModelSpecError(f"{where}: field '{name}' `const:` must be an integer, not {value!r}")
        lo, hi = props.get("minimum"), props.get("maximum")
        if (lo is not None and value < lo) or (hi is not None and value > hi):
            raise ModelSpecError(f"{where}: field '{name}' const {value} is outside the field's range "
                                 f"[{lo if lo is not None else '…'}, {hi if hi is not None else '…'}]")
        return
    if not isinstance(value, str):
        raise ModelSpecError(f"{where}: field '{name}' `const:` must be a string, not {value!r}")
    lo, hi = props.get("minLength"), props.get("maxLength")
    if (lo is not None and len(value) < lo) or (hi is not None and len(value) > hi):
        raise ModelSpecError(f"{where}: field '{name}' const '{value}' is outside the field's length "
                             f"[{lo if lo is not None else '…'}, {hi if hi is not None else '…'}]")
    pattern = props.get("pattern")
    if pattern:
        try:
            matches = re.fullmatch(str(pattern), value) is not None
        except re.error:
            matches = True  # an ECMAScript-only pattern: the C++ validator checks it
        if not matches:
            raise ModelSpecError(f"{where}: field '{name}' const '{value}' does not match the field's "
                                 f"pattern {pattern}")


def _check_own_field(name: str, props: Dict, where: str) -> None:
    """`unique:` / `const:` on a field a model declares itself, and its name."""
    if name == RESERVED_FIELD:
        raise ModelSpecError(f"{where}: a field can't be named '{name}': every model has {name}() (a copy of "
                             f"its values, as its Fields struct); rename the field")
    if "unique" in props:
        if props["unique"] != UNIQUE_OVERRIDE:
            raise ModelSpecError(f"{where}: field '{name}' `unique:` can only be `override` — every derived "
                                 f"model overrides the field with its own `const:`, no two the same")
        if const_kind(props) is None:
            raise ModelSpecError(f"{where}: field '{name}' `unique: override` needs {_CONST_FIELD}, "
                                 f"not {props.get('type', 'string')}")
        if "const" in props:
            raise ModelSpecError(f"{where}: field '{name}' is `unique: override` — it is left open here and "
                                 f"each derived model fixes it with `const:`")
    if "const" in props:
        _check_const(name, props["const"], props, where)


def _merge_property(name: str, parent: Dict, child: Dict, registry: TypeRegistry, where: str) -> Dict:
    if "unique" in child:
        raise ModelSpecError(f"{where}: field '{name}' is inherited — `unique:` belongs where the field is "
                             f"declared; a derived model fixes it with `const:`")
    if "const" in child and "const" in parent and child["const"] != parent["const"]:
        raise ModelSpecError(f"{where}: field '{name}' is already const {parent['const']} in the parent")
    merged = dict(parent)
    p_type = str(parent.get("type", "string"))
    if "type" in child:
        c_type = str(child["type"])
        p_opt, p_arr, p_base = parse_field_type(p_type)
        c_opt, c_arr, c_base = parse_field_type(c_type)
        if p_arr != c_arr:
            raise ModelSpecError(f"{where}: field '{name}' cannot change between array and non-array ({p_type} → {c_type})")
        if c_opt and not p_opt:
            raise ModelSpecError(f"{where}: field '{name}' is required in the parent and cannot become optional ({p_type} → {c_type})")
        if not _base_narrows(p_base, c_base, registry):
            raise ModelSpecError(f"{where}: field '{name}' type {c_base} is not {p_base} or a type derived from it "
                                 f"(an inherited field's type may only be replaced by a type derived from it)")
        merged["type"] = c_type

    for key, value in child.items():
        if key == "type":
            continue
        if key in _NARROW_UP + _NARROW_DOWN and key in parent:
            old, new = float(parent[key]), float(value)
            if (key in _NARROW_UP and new < old) or (key in _NARROW_DOWN and new > old):
                raise ModelSpecError(f"{where}: field '{name}' {key} {value} widens the inherited {key} {parent[key]} (a derived model may only narrow)")
            merged[key] = value
        elif key == "except":
            if not isinstance(value, list):
                raise ModelSpecError(f"{where}: field '{name}' except must be a list of integers, not {value!r}")
            merged["except"] = sorted(set(parent.get("except") or []) | set(value))
        elif key == "pattern" and parent.get("pattern"):
            merged["pattern"] = combine_patterns([str(parent["pattern"]), str(value)])
        elif key in ("nullable", "isNullable"):
            if bool(value) and not bool(parent.get(key, False)):
                raise ModelSpecError(f"{where}: field '{name}' is not nullable in the parent and cannot become nullable")
            merged[key] = value
        elif key == "enum" and "enum" in parent:
            if not set(value) <= set(parent["enum"]):
                raise ModelSpecError(f"{where}: field '{name}' enum may only keep a subset of the inherited values {parent['enum']}")
            merged[key] = value
        elif key == "const":
            _check_const(name, value, merged, where)
            merged["const"] = value
        elif key == "protoNumber" and "protoNumber" in parent and parent["protoNumber"] != value:
            raise ModelSpecError(f"{where}: field '{name}' cannot change its inherited protoNumber {parent['protoNumber']}")
        else:
            merged[key] = value
    return merged


def flatten_model(path: Path, registry: TypeRegistry, index: Optional[Dict[str, Path]] = None,
                  _visiting: Optional[List[str]] = None) -> FlatModel:
    """The model at `path` with every inherited field, as a `type: object` spec."""
    path = Path(path).resolve()
    data = load_spec(path)
    name = str(data.get("name", "")).strip()
    visiting = list(_visiting or [])
    where = str(path)
    if name in visiting:
        raise ModelSpecError(f"{where}: derivation cycle: {' → '.join(visiting + [name])}")

    own_props = data.get("properties") or {}
    if not isinstance(own_props, dict):
        raise ModelSpecError(f"{where}: 'properties' must be a mapping")

    if not is_derived_model(data, registry):
        props = {k: dict(v or {}) for k, v in own_props.items()}
        for fname, fprops in props.items():
            _check_own_field(fname, fprops, where)
        _number_own(props, list(props), level=0, where=where)
        flat = dict(data)
        flat["type"] = "object"
        flat["properties"] = props
        return FlatModel(name=name, parent=None, parent_path=None, chain=[name], data=flat)

    parent_name = str(data["type"]).strip()
    if index is None:
        index = index_models(find_spec_root(path), registry)
    parent_path = index.get(parent_name)
    if parent_path is None:
        if registry.get(parent_name) is not None:
            raise ModelSpecError(f"{where}: '{parent_name}' is a type, not a model — a model with properties can only derive from a model")
        raise ModelSpecError(f"{where}: unknown parent model '{parent_name}' (no spec with that name under {find_spec_root(path)})")

    parent = flatten_model(parent_path, registry, index, visiting + [name])
    level = len(parent.chain)
    props: Dict[str, Dict] = {}
    for fname, fprops in parent.data["properties"].items():
        props[fname] = _merge_property(fname, fprops, dict(own_props.get(fname) or {}), registry, where) \
            if fname in own_props else dict(fprops)
    new_fields = [f for f in own_props if f not in props]
    for fname in new_fields:
        props[fname] = dict(own_props[fname] or {})
        _check_own_field(fname, props[fname], where)
    _number_own(props, new_fields, level=level, where=where)

    flat = {k: v for k, v in parent.data.items() if k not in ("name", "description", "properties", "type")}
    flat.update({k: v for k, v in data.items() if k not in ("properties", "type")})
    flat["name"] = name
    flat["type"] = "object"
    if "description" not in data and "description" in parent.data:
        flat["description"] = parent.data["description"]
    flat["properties"] = props
    return FlatModel(name=name, parent=parent_name, parent_path=parent_path, chain=[name] + parent.chain,
                     data=flat, inherited=list(parent.data["properties"]))


def _number_own(props: Dict[str, Dict], own: List[str], level: int, where: str) -> None:
    """protoNumber for a model's own fields: 1… for a root model, level*100+1… for a derived one."""
    first = 1 if level == 0 else level * _LEVEL_STEP + 1
    last = first + _LEVEL_STEP - 2 if level == 0 else first + _LEVEL_STEP - 2
    taken = {int(p["protoNumber"]) for p in props.values() if "protoNumber" in p}
    n = first
    for fname in own:
        if "protoNumber" in props[fname]:
            continue
        while n in taken:
            n += 1
        if n > last:
            raise ModelSpecError(f"{where}: too many fields for derivation level {level} "
                                 f"(protobuf numbers {first}–{last}); pin numbers with protoNumber:")
        props[fname]["protoNumber"] = n
        taken.add(n)
        n += 1


# ----------------------------------------------------------------------------
# Nesting
# ----------------------------------------------------------------------------


def check_nesting(path: Path, registry: TypeRegistry, index: Optional[Dict[str, Path]] = None) -> None:
    """A model holds the models it nests by value, so it can't nest itself, directly or through
    other models (`A` has a `B` that has an `optional<A>`): that value would be infinitely large.
    Arrays don't count here (`array<A>` in `A` is a vector, which may be empty)."""
    path = Path(path).resolve()
    start = flatten_model(path, registry, index)
    if index is None:
        if not any(_nested_models(start.data)):
            return
        index = index_models(find_spec_root(path), registry)
    flats: Dict[str, FlatModel] = {start.name: start}

    def nested(name: str) -> List[Tuple[str, str]]:
        if name not in flats:
            spec = index.get(name)
            if spec is None:
                return []
            flats[name] = flatten_model(spec, registry, index)
        return [(f, m) for f, m in _nested_models(flats[name].data) if m in index or m == start.name]

    def visit(name: str, trail: List[str], seen: set) -> None:
        for fname, model in nested(name):
            step = trail + [f"{name}.{fname} ({model})"]
            if model == start.name:
                raise ModelSpecError(
                    f"{path}: model '{start.name}' nests itself by value: {' → '.join(step)}. A model holds "
                    f"the models it nests as values, so it can't contain itself, not even as optional<…>; "
                    f"refer to it by its id instead")
            if model not in seen:
                seen.add(model)
                visit(model, step, seen)

    visit(start.name, [], {start.name})


def _nested_models(flat: Dict) -> List[Tuple[str, str]]:
    """(field, model) for each field of a flattened spec whose type is a model name, not an array.
    A PascalCase name that is an enum or a type is filtered out by the caller (it is not in the
    model index)."""
    out: List[Tuple[str, str]] = []
    for fname, props in (flat.get("properties") or {}).items():
        _, array, base = parse_field_type(str((props or {}).get("type", "string")))
        if not array and base[:1].isupper():
            out.append((str(fname), base))
    return out
