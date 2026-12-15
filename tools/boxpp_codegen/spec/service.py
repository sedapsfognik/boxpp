"""The service spec: `resources:` and one key per endpoint, read and checked.

    http/<server>/<method>/<path>     http_operations()
    ws/<server>/<Model>               ws_operations()
    tgbot/<bot>/<Model>, …/text       tgbot_operations()
    rmq/<connection>/<queue>[/<Model>] rmq_queues(), rmq_operations()
    chron/<job>                       chron_operations()
    client/<name>                     service_clients()

Every generator that reads a service spec (the service skeleton, the HTTP header
models, the clients) takes the endpoints from here, so a key means the same thing
to all of them. A malformed key raises ServiceSpecError.
"""

import json
import re
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import yaml

from boxpp_codegen.common.errors import SpecError
from boxpp_codegen.common.naming import camel, pascal
from boxpp_codegen.spec.models import const_kind, find_spec_root, flatten_model, index_models, load_spec, parse_field_type
from boxpp_codegen.spec.resources import CLIENTS, load_resources, resolve
from boxpp_codegen.spec.types import TypeSpecError, load_registry


class ServiceSpecError(SpecError):
    """A service spec that breaks the dialect."""


def load_service_spec(path: Path) -> Dict:
    """The service spec at `path`: a mapping with `type: service` and a `name:`."""
    path = Path(path)
    data = yaml.safe_load(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        raise ServiceSpecError(f"{path.name}: a service spec is a mapping")
    if data.get("type") != "service":
        raise ServiceSpecError(f"{path.name}: a service spec has `type: service` (got {data.get('type')!r})")
    if not data.get("name"):
        raise ServiceSpecError(f"{path.name}: a service spec has a `name:`")
    data[SPEC_PATH_KEY] = str(path.resolve())
    return data


# Where the service spec was read from (set by load_service_spec): the model
# specs next to it define the WebSocket messages and their families.
SPEC_PATH_KEY = "__spec_path__"


@dataclass(frozen=True)
class MessageType:
    """A model in a family of messages (see boxpp_codegen/spec/models.py)."""
    model: str
    family: str              # the model that declares the `unique: override` field
    field: str               # that field: type_id (WebSocket), command (Telegram), …
    value: object            # the model's `const:` (int or str); None where it is left open
    path: str
    kind: str = "integer"    # the field's kind: "integer" or "string"
    description: str = ""
    args: Tuple[Tuple[str, bool], ...] = ()   # the other fields in order: (name, is a string)
    include: str = ""        # generated/cpp/models/<include>.hpp


@dataclass(frozen=True)
class ModelInfo:
    """What the service generator needs to know of a model."""
    model: str
    path: str
    description: str
    args: Tuple[Tuple[str, bool], ...]   # fields that are not `const:`, in order: (name, is a string)
    include: str


_PROTOCOLS: Dict[str, Tuple] = {}


def _protocol(spec: Dict):
    """(registry, model index, flattened models, models dir) of the spec's protocol; None without a spec path."""
    spec_path = spec.get(SPEC_PATH_KEY)
    if not spec_path:
        return None
    if spec_path not in _PROTOCOLS:
        try:
            registry = load_registry(spec_path)
            root = find_spec_root(Path(spec_path))
            index = index_models(root, registry)
            flats = {name: flatten_model(path, registry, index) for name, path in sorted(index.items())}
        except TypeSpecError as exc:
            raise ServiceSpecError(str(exc)) from exc
        _PROTOCOLS[spec_path] = (registry, index, flats, root / "models")
    return _PROTOCOLS[spec_path]


def _is_string_field(props: Dict, registry) -> bool:
    """Free text: a string, or a string type without a pattern (a uuid is one word, a NoteText is not)."""
    optional, array, base = parse_field_type(str(props.get("type", "string")))
    if optional or array or props.get("pattern"):
        return False
    if base == "string":
        return True
    t = registry.get(base)
    return t is not None and t.root == "string" and not t.combined_pattern()


def model_info(spec: Dict, model: str) -> Optional[ModelInfo]:
    proto = _protocol(spec)
    if proto is None or model not in proto[2]:
        return None
    registry, index, flats, models_dir = proto
    flat = flats[model]
    path = Path(index[model])
    try:
        include = str(path.relative_to(models_dir).with_suffix(""))
    except ValueError:
        include = model
    args = tuple((f, _is_string_field(props, registry))
                 for f, props in flat.data["properties"].items() if "const" not in props)
    description = " ".join(str(flat.data.get("description") or "").split())
    return ModelInfo(model, str(path), description, args, include)


def service_settings(spec: Dict) -> Optional[ModelInfo]:
    """`settings: <Model>`: the service's own settings, a model of its protocol.

    The settings JSON carries them in its `service` section; the generated
    service validates that section into the model when it starts (and refuses
    to start without it) and hands it out as `serviceSettings()`. None when the
    spec names no settings model; then a `service` section is refused.
    """
    if "settings" not in spec:
        return None
    name = spec["settings"]
    if not isinstance(name, str) or not re.fullmatch(r"[A-Z][A-Za-z0-9]*", name):
        raise ServiceSpecError(f"`settings:` names the service's settings model, e.g. `settings: LedgerSettings` "
                               f"(got {name!r})")
    info = model_info(spec, name)
    if info is None:
        raise ServiceSpecError(f"`settings: {name}`: the protocol has no model {name} (spec/models/…/{name}.yaml)")
    return info


@dataclass(frozen=True)
class ClientInfo:
    """A service this one calls (`resources: {clients: [<name>]}` and its `client/<name>` key)."""
    name: str            # ledger_admin
    service: str         # LedgerService: the service spec of the server it calls
    server: str          # admin: one of that spec's `resources.http`
    class_name: str      # LedgerServiceAdminClient: the generated client (boxpp cpp-client)
    accessor: str        # ledgerAdminClient: the generated base's accessor


_CLIENT_KEYS = ("service", "server")


def _client_spec(spec: Dict, service: str) -> Optional[Path]:
    """The spec of a service this one calls: spec/clients/…/<service>.yaml, or spec/service/…/<service>.yaml.
    None when the spec has no path (built in memory); a spec with a path must find it."""
    spec_path = spec.get(SPEC_PATH_KEY)
    if not spec_path:
        return None
    root = find_spec_root(Path(spec_path))
    for folder in ("clients", "service"):
        for candidate in sorted((root / folder).rglob(f"{service}.yaml")) if (root / folder).is_dir() else []:
            return candidate
    raise ServiceSpecError(f"client: no spec of the service {service} (spec/clients/{service}.yaml or "
                           f"spec/service/{service}.yaml): its client is generated from it")


def service_clients(spec: Dict) -> List[ClientInfo]:
    """The services a service calls, in the order `resources.clients` declares them.

        resources:
          clients: [ledger_admin, account_service]
        client/ledger_admin: {service: LedgerService, server: admin}
        client/account_service: {service: AccountServiceApi, server: private}

    Each declared name has one `client/<name>` key naming the service spec and the HTTP server of it
    the client calls (its generated client, `<Service><Server>Client`), which puts the settings entry's
    `api_key` where the called spec's `auth:` says. The settings JSON has an entry
    per name (`clients`: base_url, api_key, timeout); the generated base builds each client over the
    service's one HTTP transport and hands it out as `<name>Client()`."""
    declared = load_resources(spec)[CLIENTS]
    keys = {k[len("client/"):]: v for k, v in spec.items() if isinstance(k, str) and k.startswith("client/")}
    for name in keys:
        if name not in declared:
            raise ServiceSpecError(f"client/{name}: '{name}' is not declared in `resources: {{clients: [...]}}` "
                                   f"(declared: {', '.join(declared) or 'none'})")
    clients: List[ClientInfo] = []
    for name in declared:
        key = f"client/{name}"
        if name not in keys:
            raise ServiceSpecError(f"resources.clients declares '{name}' but there is no `{key}:` key saying which "
                                   f"service it calls, e.g. `{key}: {{service: LedgerService, server: admin}}`")
        entry = keys[name]
        if not isinstance(entry, dict):
            raise ServiceSpecError(f"{key}: a mapping `{{service: <Service>, server: <server>}}` (got {entry!r})")
        if "api_key_header" in entry:
            raise ServiceSpecError(f"{key}: `api_key_header:` is gone — the client puts the key where the called "
                                   f"spec's `auth:` says (`auth: key(header x-auth-token)`)")
        unknown = [k for k in entry if k not in _CLIENT_KEYS]
        if unknown:
            raise ServiceSpecError(f"{key}: unknown key {unknown[0]!r} (one of: {', '.join(_CLIENT_KEYS)}); where the "
                                   f"service is, its key and timeout are settings (the `clients` entry)")
        service, server = entry.get("service"), entry.get("server")
        if not isinstance(service, str) or not re.fullmatch(r"[A-Z][A-Za-z0-9]*", service):
            raise ServiceSpecError(f"{key}: `service:` names the service spec it calls, PascalCase (got {service!r})")
        if not isinstance(server, str) or not re.fullmatch(r"[a-z][a-z0-9_]*", server):
            raise ServiceSpecError(f"{key}: `server:` names that service's HTTP server (resources.http), "
                                   f"lower_snake_case (got {server!r})")
        called = _client_spec(spec, service)
        if called is not None:
            servers = load_resources(yaml.safe_load(called.read_text(encoding="utf-8")) or {}, str(called))["http"]
            if server not in servers:
                raise ServiceSpecError(f"{key}: {service} has no HTTP server '{server}' "
                                       f"(its resources.http: {', '.join(servers) or 'none'})")
        clients.append(ClientInfo(name, service, server, f"{service}{pascal(server)}Client", camel(name) + "Client"))
    return clients


def message_types(spec: Dict) -> Dict[str, MessageType]:
    """Every model of the protocol that belongs to a family of messages, by name.

    A family is a model with an integer or string field `unique: override`;
    every model derived from it is in the family and overrides that field with
    `const:`. The const tells the family's messages apart — the WebSocket
    envelope's type_id, a Telegram bot's command — and is unique within the
    family (another family may use the same values).
    """
    proto = _protocol(spec)
    if proto is None:
        return {}
    registry, index, flats, _ = proto

    out: Dict[str, MessageType] = {}
    owners: Dict[Tuple[str, object], str] = {}
    for name, flat in flats.items():
        fields = [f for f, p in flat.data["properties"].items() if p.get("unique") == "override"]
        if not fields:
            continue
        path = str(index[name])
        if len(fields) > 1:
            raise ServiceSpecError(f"{path}: {name} has {len(fields)} `unique: override` fields ({', '.join(fields)}) — "
                             f"a message belongs to one family, with one type field")
        field = fields[0]
        props = flat.data["properties"][field]
        # The family: the model in the chain that declares the field (`unique:` can't be re-declared).
        family = next(m for m in reversed(flat.chain)
                      if field in (load_spec(index[m]).get("properties") or {}))
        value = props.get("const")
        if value is not None:
            if (family, value) in owners:
                raise ServiceSpecError(f"{path}: {field} {value} is already {owners[(family, value)]}'s — within the "
                                 f"{family} family every message has its own {field}")
            owners[(family, value)] = name
        info = model_info(spec, name)
        out[name] = MessageType(name, family, field, value, path, const_kind(props) or "integer",
                                info.description, info.args, info.include)
    return out


HTTP_METHODS = ("get", "post", "put", "delete", "patch")


# Methods whose input is the path and the query string only (owner's decision).
BODYLESS_METHODS = ("get", "delete")


PATH_PARAM = re.compile(r"\{([A-Za-z_][A-Za-z0-9_]*)\}")

# `auth: <credential>(<place>)`: what an endpoint checks, and where the caller puts it.
#   key  a static secret: the server's `api_key` setting, compared
#   jwt  a signed token: verified with the server's `jwt_hs512key` (HMAC-SHA512 and `exp`)
# Places: `header <name>` (lowercase), `query <name>`, `bearer` (`authorization: Bearer <value>`, RFC 6750).
AUTH_CREDENTIALS = ("key", "jwt")
AUTH_NONE = "none"
_AUTH_FORMS = "`auth: key(header x-api-key)`, `key(query access_key)`, `key(bearer)` or `jwt(bearer)`"
# The short forms of before 2026-12-15, refused with their long form.
_AUTH_SHORT = {"api_key": "key(header x-api-key)", "jwt": "jwt(bearer)"}
_AUTH = re.compile(r"^([a-z_]+)\s*\((.*)\)$")
_HEADER_NAME = re.compile(r"[a-z][a-z0-9-]*")
_QUERY_NAME = re.compile(r"[A-Za-z_][A-Za-z0-9_.-]*")


def parse_auth(key: str, value) -> Optional[Dict[str, str]]:
    """`auth: <credential>(<place>)` → {credential, place, name}; None for `auth: none`.

        auth: key(header x-api-key)   the `api_key` setting, in the header x-api-key
        auth: key(query access_key)   the `api_key` setting, as the query parameter access_key
        auth: key(bearer)             the `api_key` setting, as `authorization: Bearer <key>`
        auth: jwt(bearer)             a JWT signed with `jwt_hs512key`, as `authorization: Bearer <token>`

    `jwt(header <name>)` and `jwt(query <name>)` work too. Every other form is refused with the
    right one."""
    where = f"{key}: `auth:`" if key else "`auth:`"
    if isinstance(value, dict):
        raise ServiceSpecError(f"{where} is one value, not a mapping — {_AUTH_FORMS}")
    if not isinstance(value, str):
        raise ServiceSpecError(f"{where} {value!r} — {_AUTH_FORMS}")
    text = value.strip()
    if text == AUTH_NONE:
        return None
    if text in _AUTH_SHORT:
        raise ServiceSpecError(f"{where} {text} — write it in full: `auth: {_AUTH_SHORT[text]}`")
    m = _AUTH.match(text)
    if not m:
        raise ServiceSpecError(f"{where} {text!r} — `<credential>(<place>)`: {_AUTH_FORMS} (`auth: none` for "
                               f"a public endpoint)")
    credential, place_text = m.group(1), m.group(2).split()
    if credential not in AUTH_CREDENTIALS:
        raise ServiceSpecError(f"{where} {text}: the credential is `key` (a static secret) or `jwt` (a signed "
                               f"token), not `{credential}` — {_AUTH_FORMS}")
    place = place_text[0] if place_text else ""
    if place == "bearer" and len(place_text) == 1:
        return {"credential": credential, "place": "bearer", "name": "authorization"}
    if place == "bearer":
        raise ServiceSpecError(f"{where} {text}: `bearer` is always the authorization header — "
                               f"`auth: {credential}(bearer)`")
    if place in ("header", "query") and len(place_text) == 2:
        name = place_text[1]
        if place == "header" and not _HEADER_NAME.fullmatch(name):
            if _HEADER_NAME.fullmatch(name.lower()):
                raise ServiceSpecError(f"{where} {text}: header names are lowercase — "
                                       f"`auth: {credential}(header {name.lower()})`")
            raise ServiceSpecError(f"{where} {text}: `{name}` is not a header name (lowercase letters, digits "
                                   f"and -, e.g. x-api-key)")
        if place == "query" and not _QUERY_NAME.fullmatch(name):
            raise ServiceSpecError(f"{where} {text}: `{name}` is not a query parameter name (e.g. access_key)")
        return {"credential": credential, "place": place, "name": name}
    if place in ("header", "query"):
        raise ServiceSpecError(f"{where} {text}: `{place}` names its {'header' if place == 'header' else 'parameter'} "
                               f"— `auth: {credential}({place} {'x-api-key' if place == 'header' else 'access_key'})`")
    raise ServiceSpecError(f"{where} {text}: the place is `header <name>`, `query <name>` or `bearer`, not "
                           f"`{' '.join(place_text)}` — {_AUTH_FORMS}")


def _reject_authorization(key: str, block: Dict) -> None:
    """`authorization:` is `auth:` since 2026-12-15, in its long form."""
    if "authorization" not in block:
        return
    old = block["authorization"]
    long_form = _AUTH_SHORT.get(old, "key(header x-api-key)") if isinstance(old, str) else "key(header x-api-key)"
    raise ServiceSpecError(f"{key + ': ' if key else ''}`authorization:` is `auth:` now, in its long form — "
                           f"`auth: {long_form}`")


def service_auth(spec: Dict) -> Optional[Dict[str, str]]:
    """The root `auth:`: what every HTTP endpoint without its own checks. None without one."""
    _reject_authorization("", spec)
    if "auth" not in spec:
        return None
    if isinstance(spec["auth"], str) and spec["auth"].strip() == AUTH_NONE:
        raise ServiceSpecError("`auth: none` at the root says nothing — leave the root `auth:` out, or name the "
                               f"credential every endpoint checks: {_AUTH_FORMS}")
    return parse_auth("", spec["auth"])


# A payload is `<encoding>::<type>`: the wire format, then a model or `array<Model>`.
ENCODINGS = {
    "json": "application/json",
    "protobuf": "application/x-protobuf",
    "multipart": "multipart/form-data",
    "sss": "application/sss",
}

_BODY_NOTATION = ("a body is `body: <encoding>::<Model>` — `json::`, `protobuf::` or `multipart::` "
                  "(`json::array<Model>` for a list)")

_ARRAY = re.compile(r"^array<\s*([A-Za-z_][A-Za-z0-9_]*)\s*>$")
_PAYLOAD = re.compile(r"^([a-z]+)::(.+)$")
_HEADER = re.compile(r"^(optional<\s*)?([A-Za-z][A-Za-z0-9-]*)(\s*>)?$")


def _body_model(key: str, value: str, mime: str, what: str):
    """(model, is_array) of a body or response value: `Model` or, for JSON, `array<Model>`."""
    value = value.strip()
    m = _ARRAY.match(value)
    if not m:
        if value.startswith("array<") or "<" in value:
            raise ServiceSpecError(f"{key}: {what} `{value}` — only a model or `array<Model>` (a list of one model)")
        return value, False
    if mime != "application/json":
        raise ServiceSpecError(f"{key}: {what} `{value}` — a list is JSON only (`json::array<Model>`)")
    return m.group(1), True


def payload(key: str, value, what: str, allowed: Tuple[str, ...]):
    """(mime, model, is_array) of `<encoding>::<Model>` or `<encoding>::array<Model>`."""
    if not isinstance(value, str) or not _PAYLOAD.match(value.strip()):
        raise ServiceSpecError(f"{key}: {what} is `<encoding>::<Model>` ({', '.join(e + '::' for e in allowed)}), "
                               f"not {value!r}")
    encoding, rest = _PAYLOAD.match(value.strip()).groups()
    if encoding not in ENCODINGS:
        raise ServiceSpecError(f"{key}: {what}: unknown encoding `{encoding}::` — one of "
                               f"{', '.join(e + '::' for e in ENCODINGS)}")
    if encoding not in allowed:
        raise ServiceSpecError(f"{key}: {what} can't be `{encoding}::` here — {', '.join(e + '::' for e in allowed)}")
    mime = ENCODINGS[encoding]
    model, is_array = _body_model(key, rest, mime, what)
    return mime, model, is_array


def reject_parameters(key: str, op: Dict, instead: str) -> None:
    """`parameters:` is gone from every endpoint kind; say what replaces it."""
    if "parameters" in op:
        raise ServiceSpecError(f"{key}: `parameters:` is gone — {instead}")


_RESPONSE_NOTATION = ("a response is `<status>: <encoding>::<Model>` (`200: json::Note`, `404: json::Error`), "
                      "or `<status>: none` for no body")

# The statuses an endpoint may declare, with the name of the generated result's constructor
# (`Result::notFound(…)`). 401 and 500 come from boxpp itself (authorization fails; a handler
# that throws, or a result boxpp can't send, such as a null or refused model), never from a handler's own
# constructor, so a spec doesn't declare them; 400 is boxpp's for invalid input and may also
# be declared for a handler's own refusals.
HTTP_STATUSES = {
    200: "ok", 201: "created", 202: "accepted", 204: "noContent", 207: "multiStatus",
    400: "badRequest", 403: "forbidden", 404: "notFound", 405: "methodNotAllowed",
    409: "conflict", 410: "gone", 412: "preconditionFailed", 413: "payloadTooLarge",
    415: "unsupportedMediaType", 422: "unprocessableEntity", 423: "locked", 429: "tooManyRequests",
    501: "notImplemented", 502: "badGateway", 503: "serviceUnavailable", 504: "gatewayTimeout",
}
DERIVED_STATUSES = {400: "an input fails validation", 401: "authorization fails", 500: "the handler throws or its result can't be sent"}

# boxpp's own error body, `json::Error`: {"error": "<message>", "code": "<optional machine code>"}.
ERROR_MODEL = "Error"


def _status(key: str, raw) -> int:
    try:
        status = int(str(raw).strip())
    except ValueError:
        raise ServiceSpecError(f"{key}: response `{raw}` is not a status code — {_RESPONSE_NOTATION}") from None
    if status in (401, 500):
        raise ServiceSpecError(f"{key}: {status} is boxpp's ({DERIVED_STATUSES[status]}) — a spec doesn't declare it")
    if status not in HTTP_STATUSES:
        raise ServiceSpecError(f"{key}: status {status} isn't one boxpp answers with — one of "
                               f"{', '.join(map(str, sorted(HTTP_STATUSES)))}")
    return status


def http_responses(key: str, block, where: str = "`responses:`") -> Dict[int, Dict]:
    """`<status>: <encoding>::<Model>` / `<status>: none` → {status: {code, name, mime, model, array, none}}."""
    if block is None:
        return {}
    if not isinstance(block, dict):
        raise ServiceSpecError(f"{key}: {where} is a mapping of statuses — {_RESPONSE_NOTATION}")
    out: Dict[int, Dict] = {}
    for raw, value in block.items():
        status = _status(key, raw)
        if isinstance(value, dict):
            raise ServiceSpecError(f"{key}: response {status} is `{status}: <encoding>::<Model>` or `{status}: none`, "
                                   f"not a mapping — {_RESPONSE_NOTATION}")
        entry = {"code": status, "name": HTTP_STATUSES[status], "mime": None, "model": None, "array": False,
                 "none": False}
        if isinstance(value, str) and value.strip() == "none":
            entry["none"] = True
        else:
            allowed = ("json", "protobuf") if 200 <= status < 300 else ("json",)
            mime, model, is_array = payload(key, value, f"response {status}", allowed)
            entry.update(mime=mime, model=model, array=is_array)
            if model == ERROR_MODEL and (is_array or status < 300):
                raise ServiceSpecError(f"{key}: response {status}: `Error` is an error body — `{status}: json::Error` "
                                       f"for a 4xx or 5xx")
        out[status] = entry
    return out


def _check_error_model_not_shadowed(spec: Dict) -> None:
    if model_info(spec, ERROR_MODEL) is not None:
        raise ServiceSpecError(f"{ERROR_MODEL} is boxpp's error body (`json::Error`) — rename the protocol's {ERROR_MODEL} model")


def _http_headers(key: str, value) -> List[Dict]:
    """`headers: [x-request-id, optional<x-trace-id>]`: each header's name and whether it is required.
    Header names are lowercase, in the spec as in code (HTTP compares them case-insensitively)."""
    if value is None:
        return []
    if not isinstance(value, list) or not value:
        raise ServiceSpecError(f"{key}: `headers:` is a list of header names, e.g. `[x-request-id, optional<x-trace-id>]`")
    headers = []
    for item in value:
        m = _HEADER.match(str(item).strip()) if isinstance(item, str) else None
        if not m or bool(m.group(1)) != bool(m.group(3)):
            raise ServiceSpecError(f"{key}: header `{item}` — a header name (`x-request-id`) or `optional<x-request-id>`")
        name = m.group(2)
        if not _HEADER_NAME.fullmatch(name):
            lower = f"optional<{name.lower()}>" if m.group(1) else name.lower()
            raise ServiceSpecError(f"{key}: header `{item}` — header names are lowercase: `{lower}`")
        headers.append({"name": name, "required": not m.group(1)})
    names = [h["name"] for h in headers]
    if len(set(n.lower() for n in names)) != len(names):
        raise ServiceSpecError(f"{key}: a header is listed twice in `headers:`")
    return headers


def _http_inputs(key: str, op: Dict) -> Dict:
    """An HTTP endpoint's inputs: `headers:`, `query:` and `body:`, each at most once."""
    reject_parameters(key, op, "an HTTP endpoint takes `headers: [<Header-Name>, …]`, `query: <Model>` and "
                               "`body: <encoding>::<Model>` as keys of its own")
    found: Dict = {"headers": _http_headers(key, op.get("headers")), "body": None, "bodyArray": False,
                   "consumes": None, "multipart": None, "query": None}
    query = op.get("query")
    if query is not None:
        if not isinstance(query, str) or "::" in query or "<" in query:
            raise ServiceSpecError(f"{key}: `query:` is one model (the query string and the {{path}} parameters), "
                                   f"not {query!r}")
        found["query"] = query.strip()
    if op.get("body") is not None:
        mime, model, is_array = payload(key, op["body"], "the body", ("json", "protobuf", "multipart"))
        if mime == "multipart/form-data":
            if is_array:
                raise ServiceSpecError(f"{key}: a multipart body is one model, not a list")
            found["multipart"] = model
        else:
            found["body"], found["bodyArray"], found["consumes"] = model, is_array, mime
    return found


def http_operations(spec: Dict) -> List[Dict[str, str]]:
    """`http/<server>/<method>/<path>` keys: an endpoint of the HTTP server <server>.

    <server> is a resources.http name (each server has its own port); the path
    is what clients call on it, path parameters written `{name}` and read into
    the `query:` model's field of that name.
    """
    resources = load_resources(spec)
    for legacy in ("operations", "paths"):
        if legacy in spec:
            raise ServiceSpecError(f"`{legacy}:` is no longer read — an HTTP endpoint is a key "
                             f"`http/<server>/<method>/<path>`")
    for name in resources["http"]:
        if name in HTTP_METHODS:
            raise ServiceSpecError(f"resources.http: a server can't be named '{name}' — `http/{name}/…` would read as a method")
    operations: List[Dict[str, str]] = []
    root_auth = service_auth(spec)
    service_wide = http_responses("responses", spec.get("responses"), "the service's `responses:`")
    for status in service_wide:
        if 200 <= status < 300:
            raise ServiceSpecError(f"responses: the service-wide `responses:` holds errors only (each endpoint "
                                   f"declares its own {status})")
    if any(isinstance(k, str) and k.startswith("http/") for k in spec):
        _check_error_model_not_shadowed(spec)
    for key, op in spec.items():
        if not isinstance(key, str) or not key.startswith("http/"):
            continue
        parts = key.split("/", 3)
        if len(parts) >= 2 and parts[1].lower() in HTTP_METHODS:
            raise ServiceSpecError(f"{key}: `http/<method>/<path>` keys are gone — the server is in the key: "
                             f"`http/<server>/<method>/<path>`")
        if len(parts) < 3:
            raise ServiceSpecError(f"{key}: an HTTP endpoint is `http/<server>/<method>/<path>`")
        server = resolve(resources, "http", parts[1], "the key's <server>", key)
        method = parts[2].lower()
        if method not in HTTP_METHODS:
            raise ServiceSpecError(f"{key}: '{parts[2]}' is not an HTTP method ({', '.join(HTTP_METHODS)})")
        path = "/" + (parts[3] if len(parts) == 4 else "")
        if not isinstance(op, dict):
            raise ServiceSpecError(f"{key}: an HTTP endpoint is a mapping")
        if "server" in op:
            raise ServiceSpecError(f"{key}: `server:` belongs in the key (`http/<server>/<method>/<path>`), not in the handler")

        op_id = op.get("operationId") or f"handleHttp{pascal(server)}{method.capitalize()}{pascal(path)}"
        for legacy in ("consumes", "produces"):
            if legacy in op:
                raise ServiceSpecError(f"{key}: `{legacy}:` is not read — the body names its encoding "
                                 f"(`body: protobuf::<Model>`), the response its media type "
                                 f"(`application/x-protobuf: <Model>`)")
        found = _http_inputs(key, op)
        has_headers = bool(found["headers"])
        body_model, multipart_model = found["body"], found["multipart"]
        if method in BODYLESS_METHODS and (body_model or multipart_model):
            raise ServiceSpecError(f"{key}: a {method.upper()} has no body — HTTP gives a {method.upper()} body no "
                             f"meaning (browsers can't send one, proxies drop it); take the input as a "
                             f"`query:` model, or make the endpoint a POST")
        query_model, path_model = found["query"], None

        path_params = PATH_PARAM.findall(path)
        if path_params:
            holder = query_model or path_model
            if not holder:
                raise ServiceSpecError(f"{key}: the path parameters {', '.join(path_params)} need a `query:` model "
                                 f"with fields of those names")
            info = model_info(spec, holder)
            if info is not None:
                fields = {name for name, _ in info.args}
                missing = [p for p in path_params if p not in fields]
                if missing:
                    raise ServiceSpecError(f"{key}: {holder} has no field {', '.join(missing)} for the path parameter")

        if has_headers and query_model and not body_model and not multipart_model:
            kind = "headers_with_query"
        elif has_headers and path_model:
            kind = "headers_with_path"
        elif path_model:
            kind = "path_only"
        elif query_model and not body_model and not multipart_model:
            kind = "query_only"
        elif has_headers and multipart_model and query_model:
            kind = "headers_with_multipart_and_query"
        elif has_headers and body_model and multipart_model:
            kind = "model_with_headers_and_multipart"
        elif has_headers and multipart_model:
            kind = "headers_with_multipart"
        elif has_headers and body_model:
            kind = "model_with_headers"
        elif body_model:
            kind = "model"
        elif has_headers:
            kind = "headers_only"
        else:
            kind = "simple"

        operation = {
            "name": op_id,
            "key": key,
            "kind": kind,
            "method": method,
            "path": path,
            "route": PATH_PARAM.sub(r":\1", path),
            "server": server,
        }
        if body_model:
            operation["bodyModel"] = body_model
            if found["bodyArray"]:
                operation["bodyArray"] = True
        if has_headers:
            operation["headersModel"] = headers_model_name(op_id)
        operation["headerNames"] = [h["name"] for h in found["headers"]]
        operation["headers"] = found["headers"]
        if multipart_model:
            operation["multipartModel"] = multipart_model
        if query_model:
            operation["queryModel"] = query_model
        if path_model:
            operation["pathModel"] = path_model
        _reject_authorization(key, op)
        auth = parse_auth(key, op["auth"]) if "auth" in op else root_auth
        if auth is not None:
            operation["auth"] = auth

        responses = http_responses(key, op.get("responses"))
        for status, entry in service_wide.items():
            mine = responses.get(status)
            if mine is not None and mine != entry:
                raise ServiceSpecError(f"{key}: response {status} differs from the service-wide one — an endpoint adds "
                                       f"statuses to the service's `responses:`, it doesn't change them")
            responses[status] = entry
        success = [s for s in responses if 200 <= s < 300]
        if len(success) != 1:
            raise ServiceSpecError(f"{key}: an endpoint declares exactly one 2xx response (e.g. `200: json::<Model>`), "
                                   f"not {len(success)}")
        derived = []
        if found["headers"] or found["query"] or found["body"] or found["multipart"] or path_params:
            derived.append(400)
        if operation.get("auth"):
            derived.append(401)
        derived.append(500)
        operation["responses"] = [responses[s] for s in sorted(responses)]
        operation["derivedStatuses"] = derived
        ok = responses[success[0]]
        operation["successStatus"] = ok["code"]
        if ok["model"]:
            operation["responseModel"], operation["produces"] = ok["model"], ok["mime"]
            if ok["array"]:
                operation["responseArray"] = True
        if found["consumes"]:
            operation["consumes"] = found["consumes"]
        operations.append(operation)
    return operations


def uses_protobuf(spec: Dict) -> bool:
    """Whether an HTTP endpoint of the service has a `protobuf::` body or response.

    A protocol compiles its models' protobuf messages only when one of its services
    does (`boxpp uses-protobuf`, read by `boxpp_generate_protocol(PROTOBUF AUTO)`)."""
    return any(uses_protobuf_operation(op) for op in http_operations(spec))


def uses_protobuf_operation(op: Dict) -> bool:
    """Whether one HTTP operation's body or one of its responses is `protobuf::`."""
    return (op.get("consumes") == "application/x-protobuf"
            or any(r.get("mime") == "application/x-protobuf" for r in op.get("responses") or []))


def headers_model_name(op_id: str) -> str:
    """The HTTP header model of an endpoint: handleHttpDemoEcho -> HttpDemoEchoHeaders."""
    return (op_id[len("handle"):] if op_id.startswith("handle") else op_id) + "Headers"


_WS_MODEL = re.compile(r"[A-Z][A-Za-z0-9]*")


def ws_operations(spec: Dict, messages: Optional[Dict[str, MessageType]] = None) -> List[Dict]:
    """`ws/<server>/<Model>` keys: a message type the WebSocket server <server> handles.

    <server> is a resources.websocket name; clients connect to
    ws://host:port/<server>. <Model> is a message: a model of a family (a base
    model with a `unique: override` field) that fixes that field with `const:`.
    The const is the envelope's type_id; the envelope's data is the <Model>; the
    reply is the `response:` model. A server takes the messages of one family.
    """
    resources = load_resources(spec)
    if messages is None:
        messages = message_types(spec)
    ops: List[Dict] = []
    server_family: Dict[str, Tuple[str, str]] = {}
    for key, op in spec.items():
        if not isinstance(key, str) or not key.startswith("ws/"):
            continue
        parts = key[3:].split("/")
        if len(parts) != 2:
            raise ServiceSpecError(f"{key}: a WebSocket message type is `ws/<server>/<Model>` — <server> a "
                             f"resources.websocket name, <Model> the message's model")
        server, model = parts
        server = resolve(resources, "websocket", server, "the key's <server>", key)
        if not _WS_MODEL.fullmatch(model):
            raise ServiceSpecError(f"{key}: '{model}' must be the message's model name (PascalCase)")
        if not isinstance(op, dict):
            raise ServiceSpecError(f"{key}: a WebSocket message type is a mapping")
        for misplaced, where in (("server", "the key (`ws/<server>/<Model>`)"),
                                 ("typeId", f"the {model} spec, as the `const:` of its family's type field")):
            if misplaced in op:
                raise ServiceSpecError(f"{key}: `{misplaced}:` belongs in {where}, not in the handler")

        reject_parameters(key, op, f"the message is the key's model ({model}), JSON in the envelope's data")
        if "body" in op:
            raise ServiceSpecError(f"{key}: a WebSocket message takes no `body:` — its model is in the key ({model})")
        if "responses" in op:
            raise ServiceSpecError(f"{key}: a WebSocket message has one reply — `response: json::<Model>`")
        reply = op.get("response")
        if reply is None:
            raise ServiceSpecError(f"{key}: `response:` must name the reply model (`response: json::<Model>`)")
        if isinstance(reply, dict):
            raise ServiceSpecError(f"{key}: `response:` is `json::<Model>`, not a mapping")
        _, response_model, reply_list = payload(key, reply, "the response", ("json",))
        if reply_list:
            raise ServiceSpecError(f"{key}: a WebSocket reply is one model, not a list")

        message = messages.get(model)
        if message is None:
            raise ServiceSpecError(f"{key}: {model} is not a message — derive it from a family base (a model with a "
                             f"field like `type_id: {{type: u32, unique: override}}`) and fix that field with `const:`")
        if message.kind != "integer":
            raise ServiceSpecError(f"{key}: {model} is a {message.family}, whose messages are told apart by a string "
                             f"({message.field}) — a WebSocket message's type_id is an integer field")
        if message.value is None:
            raise ServiceSpecError(f"{key}: {model} leaves {message.field} open — fix it in its spec "
                             f"(`{message.field}: {{const: <n>}}`); it is the message's type_id on the wire")
        if not 1 <= message.value <= 0xFFFFFFFF:
            raise ServiceSpecError(f"{key}: {model}'s {message.field} {message.value} is not a type_id — "
                             f"1 to 4294967295 (a u32 on the wire)")
        if server in server_family and server_family[server][0] != message.family:
            family, other = server_family[server]
            raise ServiceSpecError(f"{key}: {model} is a {message.family}, but the '{server}' server takes {family} "
                             f"messages ({other}) — one server, one family of messages")
        server_family.setdefault(server, (message.family, key))

        ops.append({
            "name": op.get("operationId", f"handleWs{pascal(server)}{model}"),
            "key": key,
            "path": "/" + server,
            "server": server,
            "typeId": message.value,
            "typeField": message.field,
            "family": message.family,
            "bodyModel": model,
            "responseModel": response_model,
        })
    return ops


_RMQ_NAME = re.compile(r"[A-Za-z0-9_.:-]+")              # a queue or exchange name


_RMQ_EXACT_KEY = re.compile(r"[A-Za-z0-9_-]+(\.[A-Za-z0-9_-]+)*")  # a routing key to publish on


def _rmq_split(key: str) -> List[str]:
    rest = key[len("rmq/"):]
    if "@" in rest or (rest.count("/") < 1):
        raise ServiceSpecError(f"{key}: `rmq/<queue>@<exchange>/<routing key>` keys are gone — a queue is "
                         f"`rmq/<connection>/<queue>` with its `bindings:`, and each message it takes is "
                         f"`rmq/<connection>/<queue>/<Model>`")
    return rest.split("/")


def rmq_queues(spec: Dict) -> Dict[Tuple[str, str], Dict]:
    """`rmq/<connection>/<queue>` keys: a queue the service consumes, with its bindings.

    The queue is declared on the connection (a resources.rabbitmq name) and bound
    to each `bindings:` entry (`exchange` + `routingKey`, wildcards allowed);
    the messages it takes are `rmq/<connection>/<queue>/<Model>` keys.
    """
    resources = load_resources(spec)
    queues: Dict[Tuple[str, str], Dict] = {}
    for key, op in spec.items():
        if not isinstance(key, str) or not key.startswith("rmq/"):
            continue
        parts = _rmq_split(key)
        if len(parts) != 2:
            continue
        connection, queue = parts
        connection = resolve(resources, "rabbitmq", connection, "the key's <connection>", key)
        if not _RMQ_NAME.fullmatch(queue):
            raise ServiceSpecError(f"{key}: '{queue}' is not a queue name (letters, digits, _ . : -)")
        if not isinstance(op, dict):
            raise ServiceSpecError(f"{key}: a queue is a mapping with its `bindings:`")
        extra = sorted(set(op) - {"bindings", "summary", "description"})
        if extra:
            raise ServiceSpecError(f"{key}: a queue holds its `bindings:` only ({', '.join(extra)}) — each message it "
                             f"takes is `rmq/<connection>/<queue>/<Model>`")
        bindings = op.get("bindings")
        if not isinstance(bindings, list) or not bindings:
            raise ServiceSpecError(f"{key}: `bindings:` lists where the queue takes messages from: "
                             f"- {{exchange: <exchange>, routingKey: <key, wildcards allowed>}}")
        out = []
        for b in bindings:
            if not isinstance(b, dict) or set(b) != {"exchange", "routingKey"} \
                    or not all(isinstance(b[k], str) and b[k] for k in ("exchange", "routingKey")):
                raise ServiceSpecError(f"{key}: a binding is {{exchange: <exchange>, routingKey: <key>}}, not {b!r}")
            if not _RMQ_NAME.fullmatch(b["exchange"]):
                raise ServiceSpecError(f"{key}: '{b['exchange']}' is not an exchange name")
            out.append((b["exchange"], b["routingKey"]))
        queues[(connection, queue)] = {"key": key, "connection": connection, "queue": queue, "bindings": out,
                                       "messages": [], "field": ""}
    return queues


def rmq_operations(spec: Dict, messages: Optional[Dict[str, MessageType]] = None,
                            queues: Optional[Dict[Tuple[str, str], Dict]] = None) -> List[Dict]:
    """`rmq/<connection>/<queue>/<Model>` keys: a message the queue takes.

    The body is the <Model>'s JSON. A queue that takes several messages takes
    a family: a base model with a `unique: override` field (an integer or a
    string, named as you like) that each message fixes with `const:`; the
    consumer reads that field from the body to pick the handler. A queue that
    takes one message may take any model. `response:` publishes the handler's
    result: `exchange`, `routingKey`, the model, optionally `connection`.
    """
    resources = load_resources(spec)
    if messages is None:
        messages = message_types(spec)
    if queues is None:
        queues = rmq_queues(spec)
    ops: List[Dict] = []
    for key, op in spec.items():
        if not isinstance(key, str) or not key.startswith("rmq/"):
            continue
        parts = _rmq_split(key)
        if len(parts) == 2:
            continue
        if len(parts) != 3:
            raise ServiceSpecError(f"{key}: a RabbitMQ message is `rmq/<connection>/<queue>/<Model>` "
                             f"(the queue itself is `rmq/<connection>/<queue>`)")
        connection, queue, model = parts
        connection = resolve(resources, "rabbitmq", connection, "the key's <connection>", key)
        q = queues.get((connection, queue))
        if q is None:
            raise ServiceSpecError(f"{key}: there is no queue `rmq/{connection}/{queue}` — declare it with its `bindings:`")
        if not _WS_MODEL.fullmatch(model):
            raise ServiceSpecError(f"{key}: '{model}' must be the message's model name (PascalCase)")
        if not isinstance(op, dict):
            raise ServiceSpecError(f"{key}: a RabbitMQ message is a mapping")
        if "connection" in op:
            raise ServiceSpecError(f"{key}: `connection:` belongs in the key (`rmq/<connection>/<queue>/<Model>`), "
                             f"not in the handler")
        reject_parameters(key, op, f"the message is the key's model ({model}), the body's JSON")
        if "body" in op:
            raise ServiceSpecError(f"{key}: a RabbitMQ message takes no `body:` — its model is in the key ({model})")
        info = model_info(spec, model)
        if info is None and SPEC_PATH_KEY in spec:
            raise ServiceSpecError(f"{key}: {model} is not a model of the protocol")

        response = op.get("response")
        response_model = exchange = routing_key = None
        response_connection = connection
        if response is not None:
            if not isinstance(response, dict):
                raise ServiceSpecError(f"{key}: `response:` is {{exchange, routingKey, body: json::<Model>}}")
            if any(isinstance(k, str) and k.startswith("application/") for k in response):
                raise ServiceSpecError(f"{key}: the published message is `body: json::<Model>` in `response:`, "
                                       f"not a media-type key")
            exchange, routing_key = response.get("exchange"), response.get("routingKey")
            if response.get("body") is None or not exchange or not routing_key:
                raise ServiceSpecError(f"{key}: `response:` needs `exchange:`, `routingKey:` and "
                                       f"`body: json::<Model>`")
            _, response_model, published_list = payload(key, response["body"], "the published body", ("json",))
            if published_list:
                raise ServiceSpecError(f"{key}: a published message is one model, not a list")
            if not _RMQ_EXACT_KEY.fullmatch(str(routing_key)):
                raise ServiceSpecError(f"{key}: response routingKey '{routing_key}' must be an exact key — a message "
                                 f"is published on one key, no * or #")
            if response.get("connection") is not None:
                response_connection = resolve(resources, "rabbitmq", response["connection"],
                                              "response.connection", key)
        response_info = model_info(spec, response_model) if response_model else None

        q["messages"].append((model, key))
        ops.append({
            "name": op.get("operationId", f"handleRmq{pascal(queue)}{model}"),
            "key": key,
            "connection": connection,
            "queue": queue,
            "bodyModel": model,
            "include": info.include if info else f"requests/{model}",
            "discriminator": "",
            "label": f"{queue}/{model}",
            "responseModel": response_model,
            "responseInclude": response_info.include if response_info else (response_model or ""),
            "responseConnection": response_connection,
            "exchange": exchange,
            "routingKey": routing_key,
        })

    # Per queue: one message may be any model; several are one family, told apart by its field.
    by_key = {op["key"]: op for op in ops}
    for q in queues.values():
        if not q["messages"]:
            raise ServiceSpecError(f"{q['key']}: the queue takes no messages — add `rmq/{q['connection']}/{q['queue']}/<Model>`")
        typed = [(m, k, messages.get(m)) for m, k in q["messages"]]
        if len(typed) == 1 and (typed[0][2] is None or typed[0][2].value is None):
            continue
        family = None
        for model, key, message in typed:
            if message is None:
                raise ServiceSpecError(f"{key}: the queue {q['queue']} takes {len(typed)} messages, so they are one family "
                                 f"— derive {model} from a base with a `unique: override` field and fix it with `const:`")
            if message.value is None:
                raise ServiceSpecError(f"{key}: {model} leaves {message.field} open — fix it in its spec "
                                 f"(`{message.field}: {{const: …}}`); it tells the queue's messages apart")
            if family is None:
                family = (message.family, model)
            elif message.family != family[0]:
                raise ServiceSpecError(f"{key}: {model} is a {message.family}, but the queue {q['queue']} takes "
                                 f"{family[0]} messages ({family[1]}) — one queue, one family of messages")
            q["field"] = message.field
            by_key[key]["discriminator"] = json.dumps(message.value, ensure_ascii=False)
            by_key[key]["field"] = message.field
    return ops


_DURATION_UNITS_MS = {"ms": 1, "s": 1000, "m": 60_000, "h": 3_600_000, "d": 86_400_000}


def _parse_duration_ms(text: str, key: str) -> int:
    """Parse a duration like '500ms', '30s', '5m', '2h', '1d' into milliseconds."""
    m = re.fullmatch(r"\s*(\d+)\s*(ms|s|m|h|d)\s*", str(text))
    if not m:
        raise ServiceSpecError(
            f"chron job '{key}': invalid duration '{text}' "
            f"(use e.g. 500ms, 30s, 5m, 2h, 1d)"
        )
    value = int(m.group(1)) * _DURATION_UNITS_MS[m.group(2)]
    if value <= 0:
        raise ServiceSpecError(f"chron job '{key}': duration '{text}' must be greater than zero")
    return value


def _validate_cron_field(field: str, lo: int, hi: int, key: str, expr: str) -> None:
    """Validate a single cron field against [lo, hi]. Raises on malformed input."""
    field = field.strip()
    if field == "":
        raise ServiceSpecError(f"chron job '{key}': empty field in cron '{expr}'")
    for token in field.split(","):
        token = token.strip()
        if token == "":
            raise ServiceSpecError(f"chron job '{key}': empty list element in cron '{expr}'")
        base, _, step_s = token.partition("/")
        base = base.strip()
        if step_s != "":
            if not step_s.strip().isdigit() or int(step_s) <= 0:
                raise ServiceSpecError(f"chron job '{key}': invalid step '{step_s}' in cron '{expr}'")
        if base == "*":
            continue
        if "-" in base:
            a_s, _, b_s = base.partition("-")
            a_s, b_s = a_s.strip(), b_s.strip()
            if not (a_s.lstrip("-").isdigit() and b_s.lstrip("-").isdigit()):
                raise ServiceSpecError(f"chron job '{key}': invalid range '{base}' in cron '{expr}'")
            a, b = int(a_s), int(b_s)
        else:
            if not base.lstrip("-").isdigit():
                raise ServiceSpecError(f"chron job '{key}': invalid value '{base}' in cron '{expr}'")
            a = b = int(base)
        # day-of-week allows 7 as an alias for Sunday (0)
        check_hi = hi + 1 if (lo, hi) == (0, 6) else hi
        if a < lo or b > check_hi or a > b:
            raise ServiceSpecError(
                f"chron job '{key}': value '{base}' out of range [{lo},{hi}] in cron '{expr}'"
            )


def _validate_cron(expr: str, key: str) -> str:
    """Validate a 5-field cron expression. Returns the normalized string."""
    fields = str(expr).split()
    if len(fields) != 5:
        raise ServiceSpecError(
            f"chron job '{key}': cron must have exactly 5 fields "
            f"(minute hour day-of-month month day-of-week), got '{expr}'"
        )
    ranges = [(0, 59), (0, 23), (1, 31), (1, 12), (0, 6)]
    for f, (lo, hi) in zip(fields, ranges):
        _validate_cron_field(f, lo, hi, key, expr)
    return " ".join(fields)


def chron_operations(spec: Dict) -> List[Dict]:
    """Extract scheduled-job operations from spec (chron/<job> entries)."""
    ops = []
    for key, op in spec.items():
        if not isinstance(key, str) or not key.startswith("chron/"):
            continue
        if not isinstance(op, dict):
            continue
        job = key[len("chron/"):]
        default_id = "handleChron_" + re.sub(r"[^0-9A-Za-z]+", "_", job).strip("_")
        op_id = op.get("operationId", default_id)

        schedule = op.get("schedule")
        if not isinstance(schedule, dict):
            raise ServiceSpecError(
                f"chron job '{key}' must define a 'schedule' mapping with 'every' or 'cron'"
            )
        every = schedule.get("every")
        cron = schedule.get("cron")
        run_on_start = bool(schedule.get("runOnStart", False))

        if every is not None and cron is not None:
            raise ServiceSpecError(f"chron job '{key}': 'every' and 'cron' are mutually exclusive")
        if every is None and cron is None:
            raise ServiceSpecError(f"chron job '{key}': schedule must specify either 'every' or 'cron'")

        every_ms = 0
        cron_expr = ""
        if every is not None:
            every_ms = _parse_duration_ms(every, key)
        else:
            cron_expr = _validate_cron(cron, key)

        ops.append({
            "name": op_id,
            "job": job,
            "everyMs": every_ms,
            "cron": cron_expr,
            "runOnStart": run_on_start,
        })
    return ops


_TG_COMMAND = re.compile(r"[a-z0-9_]{1,32}")


def _tg_usage(command: str, args, rest_of_line: bool) -> str:
    """"/refund <order_id> <reason…>" — the reply to arguments that do not validate."""
    words = [f"<{name}{'…' if rest_of_line and i == len(args) - 1 else ''}>" for i, (name, _) in enumerate(args)]
    return " ".join(([f"/{command}"] if command else []) + words)


def tgbot_operations(spec: Dict, messages: Optional[Dict[str, MessageType]] = None) -> List[Dict]:
    """`tgbot/<bot>/<Model>` keys: a command the Telegram bot <bot> takes.

    <bot> is a resources.tgbot name. <Model> is a message of the bot's family:
    a base model with a string field `unique: override` (e.g. `command`); each
    message fixes it with `const: <command>`. "/<command> <args>" runs the
    handler with <args> parsed (space-separated, the last string field takes the
    rest of the line) and validated as <Model>. A bot takes the messages of one
    family. `tgbot/<bot>/text` is the bot's handler for plain text (not a
    command), optionally parsed into a model (`application/sss: <Model>`).
    """
    resources = load_resources(spec)
    if messages is None:
        messages = message_types(spec)
    ops: List[Dict] = []
    bot_family: Dict[str, Tuple[str, str]] = {}
    for key, op in spec.items():
        if not isinstance(key, str) or not key.startswith("tgbot/"):
            continue
        parts = key[len("tgbot/"):].split("/")
        if len(parts) == 2 and parts[0] in ("command", "message") and parts[0] not in resources["tgbot"] \
                or parts == ["message"]:
            raise ServiceSpecError(f"{key}: `tgbot/command/…` and `tgbot/message/…` are gone — a command is a message "
                             f"of the bot's family (`tgbot/<bot>/<Model>`), plain text is `tgbot/<bot>/text`")
        if len(parts) != 2:
            raise ServiceSpecError(f"{key}: a Telegram message type is `tgbot/<bot>/<Model>` (or `tgbot/<bot>/text` for "
                             f"plain text) — <bot> a resources.tgbot name")
        bot, model = parts
        bot = resolve(resources, "tgbot", bot, "the key's <bot>", key)
        if not isinstance(op, dict):
            raise ServiceSpecError(f"{key}: a Telegram message type is a mapping")
        if "bot" in op:
            raise ServiceSpecError(f"{key}: `bot:` belongs in the key (`tgbot/<bot>/<Model>`), not in the handler")
        if model == "text":
            reject_parameters(key, op, "plain text names its model as `body: sss::<Model>`")
            param_model = payload(key, op["body"], "the body", ("sss",))[1] if op.get("body") is not None else None
        else:
            reject_parameters(key, op, f"a command is the key's model ({model}), its arguments space-separated")
            if "body" in op:
                raise ServiceSpecError(f"{key}: a command takes no `body:` — its model is in the key ({model})")
            param_model = None

        if model == "text":
            info = model_info(spec, param_model) if param_model else None
            if param_model and info is None:
                raise ServiceSpecError(f"{key}: {param_model} is not a model of the protocol")
            if param_model in messages:
                raise ServiceSpecError(f"{key}: {param_model} is a {messages[param_model].family} message, told apart by "
                                 f"its {messages[param_model].field} — plain text takes a model of no family")
            args = info.args if info else ()
            rest = bool(args) and args[-1][1]
            ops.append({
                "name": op.get("operationId", f"handleTg{pascal(bot)}Text"),
                "key": key, "bot": bot, "kind": "text", "command": "", "model": param_model,
                "description": "", "usage": _tg_usage("", args, rest) if info else "",
                "restOfLine": rest, "include": info.include if info else "",
            })
            continue

        if not _WS_MODEL.fullmatch(model):
            raise ServiceSpecError(f"{key}: '{model}' must be the message's model name (PascalCase), or `text`")
        message = messages.get(model)
        if message is None:
            raise ServiceSpecError(f"{key}: {model} is not a message — derive it from the bot's family base (a model with "
                             f"a field like `command: {{type: string, unique: override}}`) and fix that field with "
                             f"`const: <command>`")
        if message.kind != "string":
            raise ServiceSpecError(f"{key}: {model} is a {message.family}, whose messages are told apart by an integer "
                             f"({message.field}) — a Telegram message is told apart by its command, a string field")
        if message.value is None:
            raise ServiceSpecError(f"{key}: {model} leaves {message.field} open — fix it in its spec "
                             f"(`{message.field}: {{const: <command>}}`)")
        command = str(message.value)
        if not _TG_COMMAND.fullmatch(command):
            raise ServiceSpecError(f"{key}: '{command}' is not a Telegram command — 1 to 32 of a-z, 0-9 and _ "
                             f"(add `pattern: \"^[a-z0-9_]{{1,32}}$\"` to {message.family}.{message.field})")
        if bot in bot_family and bot_family[bot][0] != message.family:
            family, other = bot_family[bot]
            raise ServiceSpecError(f"{key}: {model} is a {message.family}, but the '{bot}' bot takes {family} "
                             f"messages ({other}) — one bot, one family of messages")
        bot_family.setdefault(bot, (message.family, key))
        if not message.description:
            raise ServiceSpecError(f"{key}: {model} needs a `description:` — it is /{command}'s text in the bot's menu")
        if len(message.description) > 256:
            raise ServiceSpecError(f"{key}: {model}'s description is {len(message.description)} characters — the bot "
                             f"menu takes at most 256")
        rest = bool(message.args) and message.args[-1][1]
        ops.append({
            "name": op.get("operationId", f"handleTg{pascal(bot)}{model}"),
            "key": key, "bot": bot, "kind": "command", "command": command, "model": model,
            "description": message.description, "usage": _tg_usage(command, message.args, rest),
            "restOfLine": rest, "include": message.include,
        })
    return ops
