#!/usr/bin/env python3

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
(`ordersPostgres()`, `cacheRedis()`, `publicHttp()`, …).

An endpoint names the resource it runs on — `server:` for http/ws, `connection:`
for rmq (and `response.connection:` for where its response is published),
`bot:` for tgbot. The name is always written out, even when the service
declares only one resource of that kind, so a reviewer sees on every endpoint
which resource it runs on.
"""

from __future__ import annotations

import re
from typing import Dict, List, Optional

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

# The field an endpoint of each transport kind uses to name its resource.
ENDPOINT_FIELD = {"http": "server", "websocket": "server", "rabbitmq": "connection", "tgbot": "bot"}

_NAME = re.compile(r"[a-z][a-z0-9_]*")


class ResourceSpecError(ValueError):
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
        if kind not in KINDS:
            raise ResourceSpecError(f"{where}: unknown resource kind '{kind}' (one of: {', '.join(KINDS)})")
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
    """'user_cache', 'redis' → 'userCacheRedis'."""
    parts = name.split("_")
    return parts[0] + "".join(p.capitalize() for p in parts[1:] if p) + KINDS[kind][1]


def _main(argv) -> int:
    """`boxpp_resources.py sql <service spec>` — one `<kind> <name>` line per SQL database (for CMake)."""
    import sys
    import yaml
    if len(argv) != 3 or argv[1] != "sql":
        print("usage: boxpp_resources.py sql <service spec.yaml>", file=sys.stderr)
        return 2
    with open(argv[2], encoding="utf-8") as f:
        spec = yaml.safe_load(f) or {}
    try:
        resources = load_resources(spec, argv[2])
    except ResourceSpecError as e:
        print(e, file=sys.stderr)
        return 1
    for kind in ("postgres", "mysql"):
        for name in resources[kind]:
            print(kind, name)
    return 0


if __name__ == "__main__":
    import sys
    sys.exit(_main(sys.argv))
