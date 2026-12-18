"""Named resources of a service — the `resources:` block of a service spec.

    # spec/service/OrdersService.yaml
    resources:
      http: [public, admin]          # HTTP servers
      postgres: [orders]             # PostgreSQL databases
      mysql: [legacy]                # MySQL databases
      redis: [cache, sessions]       # Redis instances
      rabbitmq: [bus]                # RabbitMQ connections
      websocket: [public]            # WebSocket servers
      tgbot: [support]               # Telegram bots

Every declared name must have an entry in the settings file (a list per kind,
`{"name": "orders", …}`) and every entry must be declared; the service refuses
to start otherwise. The generated service gets a typed accessor per name
(`getOrdersPostgres()`, `getCacheRedis()`, `getPublicHttp()`, …).

An endpoint names the resource it runs on in its key — `http/<server>/…`,
`ws/<server>/…`, `tgbot/<bot>/…`, `rmq/<connection>/…` (and
`response.connection:` for where an RMQ response is published). The name is
always written out, even when the service declares only one resource of that
kind, so a reviewer sees on every endpoint which resource it runs on.
"""

from __future__ import annotations

import re
from typing import Dict, List, Optional, Tuple

import yaml

from ..common.errors import SpecError
from ..common.naming import camel

# kind → (C++ type, accessor suffix, BaseService getter)
KINDS: Dict[str, tuple] = {
    "http": ("::HttpServiceBase", "Http", "getHttpServer"),
    "mysql": ("boxpp::MysqlClient", "Mysql", "getMysql"),
    "postgres": ("boxpp::PostgresClient", "Postgres", "getPostgres"),
    "redis": ("boxpp::RedisClient", "Redis", "getRedis"),
    "rabbitmq": ("boxpp::RmqClient", "Rmq", "getRmq"),
    "websocket": ("boxpp::WsServer", "Ws", "getWsServer"),
    "tgbot": ("boxpp::TgBotClient", "TgBot", "getTgBot"),
}

# The services a service calls are not resources: its settings model names each as a `ClientSettings`
# field, and the service builds their generated clients (`resources.clients` is refused).
_CALLED_SERVICES = ("`resources.clients` is gone — the services a service calls are `ClientSettings` fields of "
                    "its settings model (`settings:`, e.g. `ledger_admin: ClientSettings`), and the service builds "
                    "their generated clients from them over clientTransport()")

_NAME = re.compile(r"[a-z][a-z0-9_]*")


class ResourceSpecError(SpecError):
    """A service spec's `resources:` block, or an endpoint's reference to it, is wrong."""


def load_resources(spec: Dict, where: str = "service spec") -> Dict[str, List[str]]:
    """kind → declared names, in declaration order (every kind present, maybe empty)."""
    block = spec.get("resources")
    resources: Dict[str, List[str]] = {kind: [] for kind in KINDS}
    if block is None:
        return resources
    if not isinstance(block, dict):
        raise ResourceSpecError(f"{where}: 'resources' must be a mapping of kind → list of names")
    for kind, names in block.items():
        if kind == "clients":
            raise ResourceSpecError(f"{where}: {_CALLED_SERVICES}")
        if kind not in resources:
            raise ResourceSpecError(f"{where}: unknown resource kind '{kind}' (one of: {', '.join(resources)})")
        if not isinstance(names, list) or not names:
            raise ResourceSpecError(f"{where}: resources.{kind} must be a non-empty list of names, e.g. [main]")
        for name in names:
            if not isinstance(name, str) or not _NAME.fullmatch(name):
                raise ResourceSpecError(f"{where}: resources.{kind} name {name!r} must be lower_snake_case "
                                        f"([a-z][a-z0-9_]*)")
            if name in resources[kind]:
                raise ResourceSpecError(f"{where}: resources.{kind} declares '{name}' twice")
            resources[kind].append(name)
    return resources


def resolve(resources: Dict[str, List[str]], kind: str, value: Optional[str], field: str, where: str) -> str:
    """The resource an endpoint names; leaving it out is an error, even when only one is declared."""
    names = resources.get(kind, [])
    if value is None:
        if not names:
            raise ResourceSpecError(f"{where}: a {kind} endpoint needs a {kind} resource — declare one in the "
                                    f"service spec (resources: {{{kind}: [main]}})")
        raise ResourceSpecError(f"{where}: say which {kind} resource this endpoint uses with `{field}:` "
                                f"(resources.{kind}: {', '.join(names)}) — it is always written out")
    if not isinstance(value, str) or value not in names:
        raise ResourceSpecError(f"{where}: {field} {value!r} is not a declared {kind} resource "
                                f"(resources.{kind}: {', '.join(names) or 'none'})")
    return value


def accessor_name(name: str, kind: str) -> str:
    """'user_cache', 'redis' → 'getUserCacheRedis': a getter, like every function that returns a thing."""
    accessor = camel(name) + KINDS[kind][1]
    return "get" + accessor[0].upper() + accessor[1:]


def sql_databases(spec_path) -> List[Tuple[str, str]]:
    """(kind, name) of every SQL database a service spec declares: postgres first, then mysql."""
    with open(spec_path, encoding="utf-8") as f:
        spec = yaml.safe_load(f) or {}
    resources = load_resources(spec, str(spec_path))
    return [(kind, name) for kind in ("postgres", "mysql") for name in resources[kind]]
