"""Where a protocol's generated C++ lives, and how generated files name each other.

Two layouts:

- shared (the default, `boxpp <command> …`): the protocol is the only one in its
  build. Files include each other as "generated/cpp/models/<Model>.hpp", models
  sit in the global namespace and pull their enums in with `using <ns>::<Enum>;`.
  The protocol's own CMake targets are named service_protocol_*.

- per protocol (`boxpp --protocol <name> <command> …`): several protocols build
  and link together. Everything a protocol generates carries its name: files
  include each other as "<name>/models/<Model>.hpp" (the include root is
  <generated>/cpp), models and validators live in the protocol's C++ namespace,
  the .proto files are named <name>/models/<Model>.proto, the QML files
  <Name>Enums.js and <Name>Models.js, the CMake targets <name>_*.
"""

import re
from pathlib import Path
from typing import Dict, Optional

_protocol: Optional[str] = None
_NAME = re.compile(r"^[a-z][a-z0-9_]*$")


def set_protocol(name: Optional[str]) -> None:
    """Switch to the per-protocol layout for `name` (snake_case), or back to the shared one."""
    global _protocol
    if name is not None and not _NAME.match(name):
        raise ValueError(f"--protocol: '{name}' is not a snake_case name (it names folders and CMake targets)")
    _protocol = name


def protocol() -> Optional[str]:
    return _protocol


def per_protocol() -> bool:
    return _protocol is not None


def cpp(rel: str) -> str:
    """The include path of a generated C++ file, `rel` under the protocol's cpp folder
    (e.g. models/requests/Foo.hpp)."""
    return f"{_protocol}/{rel}" if _protocol else f"generated/cpp/{rel}"


_SHARED_INCLUDE = re.compile(r'#include "generated/cpp/(models|enums|types|service|client)/')


def includes(text: str) -> str:
    """A generated file whose includes were spelled the shared way ("generated/cpp/models/…"),
    with the protocol's include paths. boxpp's own runtime settings
    ("generated/cpp/settings/Settings.hpp", built with boxpp::service) stay as they are."""
    if not _protocol:
        return text
    return _SHARED_INCLUDE.sub(lambda m: f'#include "{_protocol}/{m.group(1)}/', text)


def qml_name(kind: str) -> str:
    """BoxppEnums / BoxppModels in the shared layout; <Name>Enums / <Name>Models per protocol."""
    if not _protocol:
        return f"Boxpp{kind}"
    return "".join(w[:1].upper() + w[1:] for w in _protocol.split("_") if w) + kind


# --- models: where each one is generated ------------------------------------

_locations: Dict[str, Dict[str, str]] = {}


def model_location(spec_root: Path, name: str) -> Optional[str]:
    """Where model `name` of the protocol whose spec folder is `spec_root` is generated,
    relative to the cpp folder and without an extension: models/<dir>/<Name>, or
    service/<Service>/<Name> for a model kept next to its service spec."""
    key = str(Path(spec_root).resolve())
    if key not in _locations:
        from boxpp_codegen.spec.models import load_spec
        found: Dict[str, str] = {}
        root = Path(key)
        # Every named spec that is not an enum, a type or a service: an object model or a
        # derived one (`type: <ParentModel>`), whichever folder it is in.
        candidates: Dict[str, Path] = {}
        for path in sorted(root.rglob("*.yaml")):
            rel = path.relative_to(root).parts
            if "generated" in rel or rel[0] in ("enums", "types", "external"):
                continue
            try:
                data = load_spec(path)
            except Exception:  # noqa: BLE001 — not every YAML under spec/ is a model
                continue
            if not isinstance(data, dict) or not data.get("name"):
                continue
            if data.get("type") in ("integer_enum", "string_enum", "service", "external") or "boxpp" in data:
                continue
            candidates.setdefault(str(data["name"]), path)
        for model, path in candidates.items():
            path = Path(path).resolve()
            try:
                found[model] = "models/" + path.relative_to(root / "models").with_suffix("").as_posix()
                continue
            except ValueError:
                pass
            try:
                path.relative_to(root / "service")
            except ValueError:
                continue
            owners = sorted(path.parent.glob("*Service.yaml"))
            if owners:
                found[model] = f"service/{owners[0].stem}/{model}"
        _locations[key] = found
    return _locations[key].get(name)


def enum_location(spec_root: Path, name: str) -> str:
    """Where enum `name` is generated, relative to the cpp folder, without an extension."""
    root = Path(spec_root)
    hits = sorted((root / "enums").rglob(f"{name}.yaml")) if (root / "enums").is_dir() else []
    if hits:
        return "enums/" + hits[0].relative_to(root / "enums").with_suffix("").as_posix()
    return f"enums/{name}"


# --- C++ namespaces -----------------------------------------------------------

def in_namespace(text: str, namespace: str) -> str:
    """Put every declaration of a generated header in `namespace`, leaving the
    preprocessor lines (#pragma, #include) outside it: the namespace is closed before
    an #include that follows declarations and opened again after it."""
    out = []
    inside = False
    for line in text.split("\n"):
        stripped = line.strip()
        if stripped.startswith("#"):
            if inside and stripped.startswith("#include"):
                while out and out[-1] == "":
                    out.pop()
                out.append(f"\n}} // namespace {namespace}\n")
                inside = False
            out.append(line)
            continue
        if not inside and stripped and not stripped.startswith("//"):
            out.append(f"namespace {namespace} {{\n")
            inside = True
        out.append(line)
    if inside:
        while out and out[-1] == "":
            out.pop()
        out.append(f"\n}} // namespace {namespace}\n")
    return "\n".join(out)
