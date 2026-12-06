"""boxpp type registry — derived types shared by every generator.

A type spec names its parent in `type:` and adds or narrows constraints:

    # spec/types/id.yaml              # spec/types/NoteId.yaml
    name: id                          name: NoteId
    type: u64                         type: id
    minimum: 1

The chain ends at a root primitive (i8…u64, f32, f64, string, bool), which is
what travels on the wire (JSON, protobuf, SQL, headers). Constraints are
inherited and may only narrow: a type may raise `minimum`/`minLength`, lower
`maximum`/`maxLength`, add a `pattern` (a value must match every pattern in
its chain) and add integer values to `except: [..]` (values the range allows
but the type doesn't, e.g. `except: [0]` for a non-zero amount; a derived type
keeps its parent's and may add more). Widening is an error, so every value of a derived type is a valid
value of its parent.

How a type looks in C++ (`TypeInfo.kind`):

    "strong"          a generated strong class (default, no `cpp:` block):
                      <Pascal(name)>. create(value) validates, .value()
                      extracts. No implicit conversions to or from any other
                      type. A project's types are generated into the project
                      namespace ("types/<Pascal(name)>.hpp"); boxpp's own
                      (uuid, base64) once, into boxpp:: by boxpp core
                      (<boxpp/types/<name>.hpp>, which may add free functions,
                      e.g. boxpp::generateUuid()).
    "representation"  an existing C++ type whose shape differs from the wire
                      value (spec `cpp.type` + `cpp.from` / `cpp.to`
                      expressions), e.g. timestamp →
                      std::chrono::system_clock::time_point. No class.

A spec has a `cpp:` block only for a representation: when the C++ value is not
the wire value. Behaviour beyond holding a value (generating a UUID, decoding
base64) belongs in free functions next to the generated class.

A strong type may also derive from a "representation" type (e.g. a
`Deadline` derived from `timestamp`): its value() is then that C++ type.

Where types come from (one name space; a duplicate name is an error):
  1. boxpp's own types: <boxpp>/spec/types/*.yaml (uuid, base64, timestamp, ms)
  2. the project's spec/types/*.yaml — found by walking up to 3 levels from the
     spec being generated (spec/models/X.yaml → spec/types/)
  3. legacy `type: external` specs (same discovery as before); one that
     redefines a boxpp type with the same transport is ignored.
"""

from __future__ import annotations

import os
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional

import yaml

from ..common.errors import SpecError
from ..common.naming import pascal
from .external import load_external_types
from .primitives import FLOAT_PRIMITIVES, INTEGER_PRIMITIVES, PRIMITIVE_CPP  # noqa: F401 (re-exported)

_REPO = Path(__file__).resolve().parents[3]
BOXPP_TYPES_DIR = _REPO / "spec" / "types"
# Hand-written headers that include a boxpp type's generated class and add its free functions.
BOXPP_TYPE_HEADERS_DIR = _REPO / "core" / "include" / "boxpp" / "types"

_NAME_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
_CONSTRAINT_KEYS = ("minimum", "maximum", "minLength", "maxLength", "pattern", "except")


class TypeSpecError(SpecError):
    """A type spec is invalid (bad parent, widening, cycle, duplicate name, …)."""


@dataclass
class TypeInfo:
    name: str
    parent: str                      # direct parent (a primitive or another type)
    root: str = ""                   # root primitive — the wire type
    description: str = ""
    source: str = ""                 # spec file
    is_boxpp: bool = False           # shipped by boxpp
    own: Dict[str, object] = field(default_factory=dict)   # constraints declared here
    # Resolved:
    minimum: Optional[float] = None
    maximum: Optional[float] = None
    min_length: Optional[int] = None
    max_length: Optional[int] = None
    patterns: List[str] = field(default_factory=list)
    excluded: List[int] = field(default_factory=list)       # `except: [..]`, sorted, within [minimum, maximum]
    kind: str = "strong"             # strong | representation
    cpp_class: str = ""              # strong: Pascal(name) (namespace added by the generator)
    rep_type: str = ""               # representation: the C++ type
    rep_from: str = ""               # representation: wire value → rep ({value})
    rep_to: str = ""                 # representation: rep → wire value ({value})
    include: str = ""                # representation: include directive content
    chain: List[str] = field(default_factory=list)          # [self, parent, …, root]

    # -- C++ views --------------------------------------------------------

    @property
    def root_cpp(self) -> str:
        return PRIMITIVE_CPP[self.root]

    def value_cpp(self, registry: "TypeRegistry") -> str:
        """C++ type of value() for a strong type (the parent's representation or the root primitive)."""
        rep = registry.nearest_representation(self.parent)
        return rep.rep_type if rep else self.root_cpp

    def combined_pattern(self) -> Optional[str]:
        return combine_patterns(self.patterns)


def combine_patterns(patterns: List[str]) -> Optional[str]:
    """One ECMAScript regex that fully matches only values matching every pattern."""
    unique: List[str] = []
    for p in patterns:
        if p not in unique:
            unique.append(p)
    if not unique:
        return None
    if len(unique) == 1:
        return unique[0]
    return "".join(f"(?=(?:{p})$)" for p in unique[:-1]) + f"(?:{unique[-1]})"


class TypeRegistry:
    def __init__(self) -> None:
        self.types: Dict[str, TypeInfo] = {}

    def get(self, name: str) -> Optional[TypeInfo]:
        return self.types.get(name)

    def __contains__(self, name: str) -> bool:
        return name in self.types

    def nearest_representation(self, name: str) -> Optional[TypeInfo]:
        """The closest representation type in name's chain (name itself included)."""
        t = self.types.get(name)
        while t is not None:
            if t.kind == "representation":
                return t
            t = self.types.get(t.parent)
        return None

    # -- C++ for a field of this type (used by the model generator) -------

    @staticmethod
    def strong_class(t: "TypeInfo", namespace: str):
        """(qualified class, include) of a strong type.

        boxpp's own types are generated once into boxpp:: by boxpp core; their
        header is <boxpp/types/<name>.hpp> when boxpp has one (it adds free
        functions), else the generated one.
        """
        if t.is_boxpp:
            facade = BOXPP_TYPE_HEADERS_DIR / f"{t.name}.hpp"
            include = f"<boxpp/types/{t.name}.hpp>" if facade.exists() else f"<boxpp/types/generated/{t.name}.hpp>"
            return f"boxpp::{t.cpp_class}", include
        return f"{namespace}::{t.cpp_class}", f"\"types/{t.cpp_class}.hpp\""

    def field_cpp(self, name: str, namespace: str) -> Dict[str, str]:
        """gen_type / wrap / unwrap / include for a model field of type `name`.

        wrap: wire value → C++ value, used after the wire value was validated.
        unwrap: C++ value → wire value.
        """
        t = self.types[name]
        if t.kind == "representation":
            return {"gen_type": t.rep_type, "wrap": t.rep_from, "unwrap": t.rep_to,
                    "include": t.include, "strong": ""}
        cls, include = self.strong_class(t, namespace)
        rep = self.nearest_representation(t.parent)
        to_value = rep.rep_from if rep else "{value}"     # wire → value()
        from_value = rep.rep_to if rep else "{value}"     # value() → wire
        return {
            "gen_type": cls,
            "wrap": f"boxpp::detail::StrongTypeAccess::make<{cls}>({to_value})",
            "unwrap": from_value.replace("{value}", "{value}.value()"),
            "include": include,
            "strong": cls,
        }


# ----------------------------------------------------------------------------
# Loading
# ----------------------------------------------------------------------------


def _read_type_spec(path: Path, is_boxpp: bool) -> Optional[TypeInfo]:
    try:
        data = yaml.safe_load(path.read_text(encoding="utf-8"))
    except Exception as exc:  # noqa: BLE001
        raise TypeSpecError(f"{path}: cannot parse YAML: {exc}") from exc
    if not isinstance(data, dict):
        raise TypeSpecError(f"{path}: a type spec must be a mapping")
    name = str(data.get("name", "")).strip()
    parent = str(data.get("type", "")).strip()
    if not name or not _NAME_RE.match(name):
        raise TypeSpecError(f"{path}: 'name' must be an identifier, got '{name}'")
    if not parent:
        raise TypeSpecError(f"{path}: missing 'type' (the parent type)")
    if "properties" in data:
        raise TypeSpecError(f"{path}: type specs have no 'properties' (deriving models is not supported yet)")

    info = TypeInfo(name=name, parent=parent, description=str(data.get("description", "") or "").strip(),
                    source=str(path), is_boxpp=is_boxpp)
    for key in _CONSTRAINT_KEYS:
        if key in data and data[key] is not None:
            info.own[key] = data[key]

    cpp = data.get("cpp")
    if cpp is not None:
        if not isinstance(cpp, dict):
            raise TypeSpecError(f"{path}: 'cpp' must be a mapping")
        if "class" in cpp:
            raise TypeSpecError(f"{path}: 'cpp.class' is not supported: a type without a `cpp:` block is generated "
                                f"as a strong class; put behaviour in free functions. `cpp:` is only for a C++ "
                                f"representation that differs from the wire value (cpp.type, cpp.from, cpp.to)")
        if "type" in cpp:
            info.kind = "representation"
            info.rep_type = str(cpp["type"])
            info.rep_from = str(cpp.get("from", ""))
            info.rep_to = str(cpp.get("to", ""))
            info.include = str(cpp.get("include", ""))
            if "{value}" not in info.rep_from or "{value}" not in info.rep_to:
                raise TypeSpecError(f"{path}: cpp.from and cpp.to must contain the {{value}} placeholder")
        else:
            raise TypeSpecError(f"{path}: 'cpp' needs 'type', 'from' and 'to' (a C++ representation of the wire value)")
    if info.kind == "strong":
        info.cpp_class = pascal(name)
    return info


def _load_dir(registry: TypeRegistry, directory: Path, is_boxpp: bool) -> None:
    if not directory.is_dir():
        return
    for path in sorted(directory.rglob("*.yaml")):
        info = _read_type_spec(path, is_boxpp)
        existing = registry.get(info.name)
        if existing is not None:
            if existing.source == info.source:
                continue
            raise TypeSpecError(f"{path}: type '{info.name}' is already defined in {existing.source}")
        if info.name in PRIMITIVE_CPP:
            raise TypeSpecError(f"{path}: '{info.name}' is a primitive and cannot be redefined")
        registry.types[info.name] = info


def _find_project_types_dir(start: Path) -> Optional[Path]:
    """spec/types next to (or up to 3 levels above) the spec being generated."""
    d = start if start.is_dir() else start.parent
    for _ in range(4):
        candidate = d / "types"
        if candidate.is_dir() and candidate.resolve() != BOXPP_TYPES_DIR:
            return candidate
        if d.name == "types" and d.resolve() != BOXPP_TYPES_DIR:
            return d
        if d.parent == d:
            break
        d = d.parent
    return None


def _load_legacy_external(registry: TypeRegistry, start: Path) -> None:
    """`type: external` specs, discovered as the model generator always did."""
    scan_root = str(start if start.is_dir() else start.parent)
    for _ in range(3):
        parent = os.path.dirname(scan_root)
        if parent == scan_root:
            break
        scan_root = parent
        found = load_external_types(scan_root)
        if found:
            for name, ext in found.items():
                existing = registry.get(name)
                if existing is not None:
                    if existing.is_boxpp and existing.parent == ext.transport_type:
                        continue  # an old copy of a type boxpp now ships
                    raise TypeSpecError(f"external type '{name}' (in {scan_root}) conflicts with {existing.source}")
                registry.types[name] = TypeInfo(
                    name=name, parent=ext.transport_type, description=ext.description,
                    source=f"{scan_root} (external)", kind="representation",
                    rep_type=ext.gen_type, rep_from=ext.wrap, rep_to=ext.unwrap, include=ext.include)
            return


# ----------------------------------------------------------------------------
# Resolution
# ----------------------------------------------------------------------------


def _num(value: object, where: str, key: str):
    """int when the spec wrote an integer (exact for 64-bit bounds), else float."""
    if isinstance(value, bool):
        raise TypeSpecError(f"{where}: '{key}' must be a number, got {value!r}")
    if isinstance(value, int):
        return value
    try:
        text = str(value).strip()
        return int(text) if re.fullmatch(r"[+-]?\d+", text) else float(text)
    except Exception as exc:  # noqa: BLE001
        raise TypeSpecError(f"{where}: '{key}' must be a number, got {value!r}") from exc


def apply_constraints(target: TypeInfo, own: Dict[str, object], where: str) -> None:
    """Narrow target's resolved constraints with `own`; raise on widening."""
    root = target.root
    numeric = root in INTEGER_PRIMITIVES or root in FLOAT_PRIMITIVES
    own_excluded: List[int] = []
    for key, value in own.items():
        if key in ("minimum", "maximum") and not numeric:
            raise TypeSpecError(f"{where}: '{key}' needs a numeric type, '{target.name}' is a {root}")
        if key in ("minLength", "maxLength", "pattern") and root != "string":
            raise TypeSpecError(f"{where}: '{key}' needs a string type, '{target.name}' is a {root}")
        if key == "minimum":
            v = _num(value, where, key)
            if target.minimum is not None and v < target.minimum:
                raise TypeSpecError(f"{where}: minimum {value} widens the inherited minimum {_fmt(target.minimum)} (constraints may only narrow)")
            target.minimum = v
        elif key == "maximum":
            v = _num(value, where, key)
            if target.maximum is not None and v > target.maximum:
                raise TypeSpecError(f"{where}: maximum {value} widens the inherited maximum {_fmt(target.maximum)} (constraints may only narrow)")
            target.maximum = v
        elif key == "minLength":
            v = int(_num(value, where, key))
            if target.min_length is not None and v < target.min_length:
                raise TypeSpecError(f"{where}: minLength {v} widens the inherited minLength {target.min_length} (constraints may only narrow)")
            target.min_length = v
        elif key == "maxLength":
            v = int(_num(value, where, key))
            if target.max_length is not None and v > target.max_length:
                raise TypeSpecError(f"{where}: maxLength {v} widens the inherited maxLength {target.max_length} (constraints may only narrow)")
            target.max_length = v
        elif key == "pattern":
            p = str(value)
            try:
                re.compile(p)
            except re.error as exc:
                raise TypeSpecError(f"{where}: pattern {p!r} is not a valid regex: {exc}") from exc
            if p not in target.patterns:
                target.patterns.append(p)
        elif key == "except":
            if root not in INTEGER_PRIMITIVES:
                raise TypeSpecError(f"{where}: 'except' needs an integer type, '{target.name}' is a {root}")
            if not isinstance(value, list) or not value:
                raise TypeSpecError(f"{where}: 'except' must be a non-empty list of integers, got {value!r}")
            for v in value:
                if isinstance(v, bool) or not isinstance(v, int):
                    raise TypeSpecError(f"{where}: 'except' values must be integers, got {v!r}")
                own_excluded.append(v)
    if target.minimum is not None and target.maximum is not None and target.minimum > target.maximum:
        raise TypeSpecError(f"{where}: minimum {_fmt(target.minimum)} is greater than maximum {_fmt(target.maximum)}")
    if target.min_length is not None and target.max_length is not None and target.min_length > target.max_length:
        raise TypeSpecError(f"{where}: minLength {target.min_length} is greater than maxLength {target.max_length}")

    def in_range(v: int) -> bool:
        return (target.minimum is None or v >= target.minimum) and (target.maximum is None or v <= target.maximum)

    for v in own_excluded:
        if not in_range(v):
            raise TypeSpecError(f"{where}: except {v} is outside the range [{_fmt(target.minimum) if target.minimum is not None else '…'}, "
                                f"{_fmt(target.maximum) if target.maximum is not None else '…'}], so it can never occur")
    # Inherited exceptions a narrower range already rules out are dropped.
    target.excluded = sorted({v for v in target.excluded + own_excluded if in_range(v)})


def _fmt(v: float) -> str:
    return str(int(v)) if float(v).is_integer() else str(v)


def _resolve(registry: TypeRegistry, name: str, visiting: List[str]) -> TypeInfo:
    t = registry.types[name]
    if t.root:
        return t
    if name in visiting:
        raise TypeSpecError(f"{t.source}: derivation cycle: {' → '.join(visiting + [name])}")
    if t.parent in PRIMITIVE_CPP:
        t.root = "bool" if t.parent == "boolean" else t.parent
        t.chain = [name, t.root]
    elif t.parent in registry.types:
        parent = _resolve(registry, t.parent, visiting + [name])
        t.root = parent.root
        t.chain = [name] + parent.chain
        t.minimum, t.maximum = parent.minimum, parent.maximum
        t.min_length, t.max_length = parent.min_length, parent.max_length
        t.patterns = list(parent.patterns)
        t.excluded = list(parent.excluded)
    else:
        raise TypeSpecError(f"{t.source}: unknown parent type '{t.parent}' "
                            f"(expected a primitive — {', '.join(sorted(set(PRIMITIVE_CPP) - {'boolean'}))} — or a type in spec/types)")
    if t.kind == "representation" and t.parent not in PRIMITIVE_CPP:
        raise TypeSpecError(f"{t.source}: a type with a C++ representation (cpp.type) must derive from a primitive")
    apply_constraints(t, t.own, t.source)
    return t


def load_registry(spec_path: Optional[str] = None, extra_dirs: Optional[List[str]] = None) -> TypeRegistry:
    """All types visible to `spec_path`: boxpp's, the project's, legacy externals."""
    registry = TypeRegistry()
    _load_dir(registry, BOXPP_TYPES_DIR, is_boxpp=True)
    for d in extra_dirs or []:
        _load_dir(registry, Path(d), is_boxpp=False)
    if spec_path:
        start = Path(spec_path).resolve()
        project = _find_project_types_dir(start)
        if project is not None:
            _load_dir(registry, project, is_boxpp=False)
        _load_legacy_external(registry, start)
    for name in list(registry.types):
        _resolve(registry, name, [])
    return registry


def load_registry_or_exit(spec_path: Optional[str] = None, extra_dirs: Optional[List[str]] = None) -> TypeRegistry:
    try:
        return load_registry(spec_path, extra_dirs)
    except TypeSpecError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        raise SystemExit(1)


def resolve_field_constraints(registry: TypeRegistry, type_name: str, field_constraints: Dict[str, object],
                              where: str) -> TypeInfo:
    """Constraints of a field of type `type_name`, narrowed by the field's own (copy)."""
    base = registry.types[type_name]
    merged = TypeInfo(name=type_name, parent=base.parent, root=base.root, minimum=base.minimum, maximum=base.maximum,
                      min_length=base.min_length, max_length=base.max_length, patterns=list(base.patterns),
                      excluded=list(base.excluded))
    apply_constraints(merged, {k: v for k, v in field_constraints.items() if v is not None}, where)
    return merged


if __name__ == "__main__":
    # CLI: print the resolved registry for a spec path (or just boxpp's types).
    reg = load_registry_or_exit(sys.argv[1] if len(sys.argv) > 1 else None)
    for n, t in sorted(reg.types.items()):
        c = {k: v for k, v in (("minimum", t.minimum), ("maximum", t.maximum), ("minLength", t.min_length),
                                ("maxLength", t.max_length), ("pattern", t.combined_pattern()),
                                ("except", t.excluded or None)) if v is not None}
        print(f"{n}: {' → '.join(t.chain)}  kind={t.kind}  {c}")
