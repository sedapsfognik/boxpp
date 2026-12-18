"""A service's settings model, generated from its spec's `resources:`.

    # generated from BillingService.yaml's resources: BillingServiceSettingsBase
    base: BaseSettings                 # always
    public_http: HttpSettings          # resources.http: [public, admin, callbacks]
    admin_http: HttpSettings
    callbacks_http: HttpSettings
    billing_postgres: DbSettings       # resources.postgres: [billing]
    events_rmq: RmqSettings            # resources.rabbitmq: [events]

Every field is required, so the settings JSON (flat: one key per resource) misses no resource; the model
is strict (a key it has no field for is an error), so it carries no leftover. A resource's key is its
accessor's name after `get`, in snake case (`public_http` ↔ `getPublicHttp()`): unique across kinds, never a C++ keyword. The
service's own settings model, `settings: <Model>`, derives from it (`type: BillingServiceSettingsBase`)
and adds its fields; a spec without one runs on the generated model as it is.

The model has no file of its own: it is read from the service spec at `<spec>.yaml#settings`
(`load_spec`, `index_models`), so it can't go stale.
"""

from pathlib import Path
from typing import Dict, Optional

import yaml

from boxpp_codegen.common.errors import SpecError
from boxpp_codegen.spec.resources import KINDS, load_resources

# Where a spec's generated settings model is read from: `<service spec>#settings`.
SETTINGS_SUFFIX = "#settings"

# kind → (the settings model of one resource of it, the key's suffix: the accessor's in snake case)
RESOURCE_SETTINGS = {
    "http": ("HttpSettings", "http"),
    "mysql": ("DbSettings", "mysql"),
    "postgres": ("DbSettings", "postgres"),
    "redis": ("RedisSettings", "redis"),
    "rabbitmq": ("RmqSettings", "rmq"),
    "websocket": ("WsSettings", "ws"),
    "tgbot": ("TgBotSettings", "tg_bot"),
}
assert set(RESOURCE_SETTINGS) == set(KINDS)


class SettingsSpecError(SpecError):
    """A service's settings model that can't be generated or derived from."""


def settings_base_name(service_name: str) -> str:
    """BillingService → BillingServiceSettingsBase."""
    return f"{service_name}SettingsBase"


def resource_key(kind: str, name: str) -> str:
    """The settings key of a resource: `public`, http → public_http."""
    return f"{name}_{RESOURCE_SETTINGS[kind][1]}"


def is_settings_path(path) -> bool:
    return str(path).endswith(SETTINGS_SUFFIX)


def settings_path(service_spec) -> Path:
    """Where the generated settings model of the service spec at `service_spec` is read from."""
    return Path(str(Path(service_spec).resolve()) + SETTINGS_SUFFIX)


def settings_base_spec(service: Dict, where: str) -> Dict:
    """The generated settings model of a service spec (a mapping), as a model spec."""
    name = service.get("name")
    if not name:
        raise SettingsSpecError(f"{where}: a service spec has a `name:`")
    resources = load_resources(service, where)
    properties: Dict[str, Dict] = {"base": {"type": "BaseSettings", "description": "The service's name, logs and crash dumps"}}
    for kind, names in resources.items():
        model = RESOURCE_SETTINGS[kind][0]
        for resource in names:
            properties[resource_key(kind, resource)] = {"type": model, "description": f"resources.{kind} '{resource}'"}
    return {
        "name": settings_base_name(name),
        "type": "object",
        "description": f"{name}'s settings, from its spec's resources: one required field per resource (boxpp, generated)",
        "strict": True,
        "properties": properties,
    }


def load_settings_base(path) -> Dict:
    """The generated settings model read from `<service spec>#settings`."""
    spec_file = Path(str(path)[:-len(SETTINGS_SUFFIX)])
    service = yaml.safe_load(spec_file.read_text(encoding="utf-8"))
    if not isinstance(service, dict) or service.get("type") != "service":
        raise SettingsSpecError(f"{path}: {spec_file.name} is not a service spec")
    return settings_base_spec(service, str(spec_file))


def settings_model_name(service: Dict) -> str:
    """The model a service's settings JSON is read into: its `settings: <Model>`, or the generated one."""
    own = service.get("settings")
    return own if isinstance(own, str) and own else settings_base_name(str(service.get("name")))


def service_spec_of(path: Path) -> Optional[Dict]:
    """The spec at `path` when it is a service spec (`type: service` with a `name:`), else None."""
    try:
        data = yaml.safe_load(Path(path).read_text(encoding="utf-8"))
    except (OSError, yaml.YAMLError):
        return None
    return data if isinstance(data, dict) and data.get("type") == "service" and data.get("name") else None
