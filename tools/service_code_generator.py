#!/usr/bin/env python3
"""Service code generator for boxpp.

Generates C++ service interface headers from Swagger-like service specs.
Supports both minimal boxpp-specific format and full Swagger 2.0 specs.
"""

__version__ = "1.0"

import sys
from pathlib import Path
from dataclasses import dataclass
from typing import Dict, List, Optional, Tuple

import json
import re

import yaml

sys.path.insert(0, str(Path(__file__).resolve().parent))
from boxpp_resources import ENDPOINT_FIELD, KINDS, accessor_name, load_resources, resolve  # noqa: E402


def _load_service_spec(path: Path) -> Dict:
    """Load and parse service specification from YAML file."""
    data = yaml.safe_load(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        raise ValueError("Service specification must be a mapping at the top level")
    data[_SPEC_PATH_KEY] = str(path.resolve())
    return data


# Where the service spec was read from (set by _load_service_spec): the model
# specs next to it define the WebSocket messages and their families.
_SPEC_PATH_KEY = "__spec_path__"


@dataclass(frozen=True)
class MessageType:
    """A model in a family of messages (see tools/boxpp_models.py)."""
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
    from boxpp_models import find_spec_root, flatten_model, index_models  # noqa: E402
    from boxpp_types import TypeSpecError, load_registry  # noqa: E402
    spec_path = spec.get(_SPEC_PATH_KEY)
    if not spec_path:
        return None
    if spec_path not in _PROTOCOLS:
        try:
            registry = load_registry(spec_path)
            root = find_spec_root(Path(spec_path))
            index = index_models(root, registry)
            flats = {name: flatten_model(path, registry, index) for name, path in sorted(index.items())}
        except TypeSpecError as exc:
            raise ValueError(str(exc)) from exc
        _PROTOCOLS[spec_path] = (registry, index, flats, root / "models")
    return _PROTOCOLS[spec_path]


def _is_string_field(props: Dict, registry) -> bool:
    """Free text: a string, or a string type without a pattern (a uuid is one word, a NoteText is not)."""
    from boxpp_models import parse_field_type  # noqa: E402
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


def message_types(spec: Dict) -> Dict[str, MessageType]:
    """Every model of the protocol that belongs to a family of messages, by name.

    A family is a model with an integer or string field `unique: override`;
    every model derived from it is in the family and overrides that field with
    `const:`. The const tells the family's messages apart — the WebSocket
    envelope's type_id, a Telegram bot's command — and is unique within the
    family (another family may use the same values).
    """
    from boxpp_models import const_kind, load_spec  # noqa: E402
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
            raise ValueError(f"{path}: {name} has {len(fields)} `unique: override` fields ({', '.join(fields)}) — "
                             f"a message belongs to one family, with one type field")
        field = fields[0]
        props = flat.data["properties"][field]
        # The family: the model in the chain that declares the field (`unique:` can't be re-declared).
        family = next(m for m in reversed(flat.chain)
                      if field in (load_spec(index[m]).get("properties") or {}))
        value = props.get("const")
        if value is not None:
            if (family, value) in owners:
                raise ValueError(f"{path}: {field} {value} is already {owners[(family, value)]}'s — within the "
                                 f"{family} family every message has its own {field}")
            owners[(family, value)] = name
        info = model_info(spec, name)
        out[name] = MessageType(name, family, field, value, path, const_kind(props) or "integer",
                                info.description, info.args, info.include)
    return out


HTTP_METHODS = ("get", "post", "put", "delete", "patch")
_PATH_PARAM = re.compile(r"\{([A-Za-z_][A-Za-z0-9_]*)\}")


_BODY_NOTATION = "a request body is `- application/json: <Model>` (or `application/x-protobuf: <Model>`)"
_RESPONSE_NOTATION = "a response is `\"200\": {application/json: <Model>}` (or `application/x-protobuf: <Model>`)"


def _http_parameters(key: str, params) -> Dict[str, Optional[str]]:
    """The models of an HTTP endpoint's `parameters:` list."""
    found: Dict[str, Optional[str]] = {"headers": None, "body": None, "consumes": None, "multipart": None,
                                       "query": None, "path": None}
    for p in params if isinstance(params, list) else []:
        if not isinstance(p, dict):
            continue
        for legacy in ("body", "in", "schema"):
            if legacy in p:
                raise ValueError(f"{key}: parameter `{legacy}:` is not read — {_BODY_NOTATION}")
        if "header" in p:
            found["headers"] = "yes"
        elif isinstance(p.get("path"), str):
            found["path"] = p["path"].strip()
        elif isinstance(p.get("application/x-protobuf"), str):
            found["body"], found["consumes"] = p["application/x-protobuf"].strip(), "application/x-protobuf"
        elif isinstance(p.get("application/json"), str):
            found["body"], found["consumes"] = p["application/json"].strip(), "application/json"
        elif "multipart/form-data" in p:
            mp = p["multipart/form-data"]
            found["multipart"] = mp.strip() if isinstance(mp, str) else (mp.get("type") if isinstance(mp, dict) else None)
        elif isinstance(p.get("query"), str):
            found["query"] = p["query"].strip()
    return found


def _collect_operations(spec: Dict) -> List[Dict[str, str]]:
    """`http/<server>/<method>/<path>` keys: an endpoint of the HTTP server <server>.

    <server> is a resources.http name (each server has its own port); the path
    is what clients call on it, path parameters written `{name}` and read into
    the `query:` (or `path:`) model's field of that name.
    """
    resources = load_resources(spec)
    for legacy in ("operations", "paths"):
        if legacy in spec:
            raise ValueError(f"`{legacy}:` is no longer read — an HTTP endpoint is a key "
                             f"`http/<server>/<method>/<path>`")
    for name in resources["http"]:
        if name in HTTP_METHODS:
            raise ValueError(f"resources.http: a server can't be named '{name}' — `http/{name}/…` would read as a method")
    operations: List[Dict[str, str]] = []
    for key, op in spec.items():
        if not isinstance(key, str) or not key.startswith("http/"):
            continue
        parts = key.split("/", 3)
        if len(parts) >= 2 and parts[1].lower() in HTTP_METHODS:
            raise ValueError(f"{key}: `http/<method>/<path>` keys are gone — the server is in the key: "
                             f"`http/<server>/<method>/<path>`")
        if len(parts) < 3:
            raise ValueError(f"{key}: an HTTP endpoint is `http/<server>/<method>/<path>`")
        server = resolve(resources, "http", parts[1], "the key's <server>", key)
        method = parts[2].lower()
        if method not in HTTP_METHODS:
            raise ValueError(f"{key}: '{parts[2]}' is not an HTTP method ({', '.join(HTTP_METHODS)})")
        path = "/" + (parts[3] if len(parts) == 4 else "")
        if not isinstance(op, dict):
            raise ValueError(f"{key}: an HTTP endpoint is a mapping")
        if "server" in op:
            raise ValueError(f"{key}: `server:` belongs in the key (`http/<server>/<method>/<path>`), not in the handler")

        op_id = op.get("operationId") or f"handleHttp{_pascal_words(server)}{method.capitalize()}{_pascal_words(path)}"
        for legacy in ("consumes", "produces"):
            if legacy in op:
                raise ValueError(f"{key}: `{legacy}:` is not read — the media type is the key of the body "
                                 f"parameter and of the response (`application/x-protobuf: <Model>`)")
        found = _http_parameters(key, op.get("parameters") or [])
        has_headers = found["headers"] is not None
        body_model, multipart_model = found["body"], found["multipart"]
        query_model, path_model = found["query"], found["path"]

        path_params = _PATH_PARAM.findall(path)
        if path_params:
            holder = query_model or path_model
            if not holder:
                raise ValueError(f"{key}: the path parameters {', '.join(path_params)} need a `query:` model "
                                 f"with fields of those names")
            info = model_info(spec, holder)
            if info is not None:
                fields = {name for name, _ in info.args}
                missing = [p for p in path_params if p not in fields]
                if missing:
                    raise ValueError(f"{key}: {holder} has no field {', '.join(missing)} for the path parameter")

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
            "route": _PATH_PARAM.sub(r":\1", path),
            "server": server,
        }
        if body_model:
            operation["bodyModel"] = body_model
        if has_headers:
            operation["headersModel"] = f"{op_id.replace('handle', '')}Headers"
        if multipart_model:
            operation["multipartModel"] = multipart_model
        if query_model:
            operation["queryModel"] = query_model
        if path_model:
            operation["pathModel"] = path_model
        auth_spec = op.get("authorization")
        if isinstance(auth_spec, dict) and auth_spec.get("type"):
            operation["authType"] = auth_spec["type"]

        responses = op.get("responses") or {}
        if not isinstance(responses, dict):
            raise ValueError(f"{key}: `responses:` is a mapping of status codes — {_RESPONSE_NOTATION}")
        for status, response in responses.items():
            if not isinstance(response, dict):
                raise ValueError(f"{key}: response \"{status}\" is a mapping — {_RESPONSE_NOTATION}")
            for legacy in ("schema", "type", "$ref"):
                if legacy in response:
                    raise ValueError(f"{key}: response \"{status}\" `{legacy}:` is not read — {_RESPONSE_NOTATION}")
        for mime, value in (responses.get("200") or responses.get(200) or {}).items():
            if isinstance(mime, str) and mime.startswith("application/") and isinstance(value, str):
                operation["responseModel"], operation["produces"] = value.strip(), mime
                break
        if found["consumes"]:
            operation["consumes"] = found["consumes"]
        operations.append(operation)
    return operations


def _http_key_to_filename(op: Dict) -> str:
    """Endpoint header name: http/admin/get/notes/{public_id} -> HttpAdminGetNotesPublicId."""
    return "Http" + _pascal_words(op["server"]) + op["method"].capitalize() + _pascal_words(op["path"])


_WS_MODEL = re.compile(r"[A-Z][A-Za-z0-9]*")


def _first_json_model(block) -> Optional[str]:
    """The model of the first `application/…: Model` entry of a parameters list or response mapping."""
    items = block if isinstance(block, list) else [block]
    for item in items:
        if isinstance(item, dict):
            for mime, model in item.items():
                if isinstance(mime, str) and mime.startswith("application/") and isinstance(model, str):
                    return model
    return None


def _pascal_words(text: str) -> str:
    return "".join(w[:1].upper() + w[1:] for w in re.split(r"[^0-9A-Za-z]+", text) if w)


def _collect_ws_operations(spec: Dict, messages: Optional[Dict[str, MessageType]] = None) -> List[Dict]:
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
            raise ValueError(f"{key}: a WebSocket message type is `ws/<server>/<Model>` — <server> a "
                             f"resources.websocket name, <Model> the message's model")
        server, model = parts
        server = resolve(resources, "websocket", server, "the key's <server>", key)
        if not _WS_MODEL.fullmatch(model):
            raise ValueError(f"{key}: '{model}' must be the message's model name (PascalCase)")
        if not isinstance(op, dict):
            raise ValueError(f"{key}: a WebSocket message type is a mapping")
        for misplaced, where in (("server", "the key (`ws/<server>/<Model>`)"),
                                 ("typeId", f"the {model} spec, as the `const:` of its family's type field")):
            if misplaced in op:
                raise ValueError(f"{key}: `{misplaced}:` belongs in {where}, not in the handler")

        body_model = _first_json_model(op.get("parameters") or [])
        if body_model is not None and body_model != model:
            raise ValueError(f"{key}: parameters name {body_model}, but the key names {model}: they must be the same model")
        response_model = _first_json_model(op.get("response") or op.get("responses") or {})
        if response_model is None:
            raise ValueError(f"{key}: `response:` must name the reply model (`application/json: <Model>`)")

        message = messages.get(model)
        if message is None:
            raise ValueError(f"{key}: {model} is not a message — derive it from a family base (a model with a "
                             f"field like `type_id: {{type: u32, unique: override}}`) and fix that field with `const:`")
        if message.kind != "integer":
            raise ValueError(f"{key}: {model} is a {message.family}, whose messages are told apart by a string "
                             f"({message.field}) — a WebSocket message's type_id is an integer field")
        if message.value is None:
            raise ValueError(f"{key}: {model} leaves {message.field} open — fix it in its spec "
                             f"(`{message.field}: {{const: <n>}}`); it is the message's type_id on the wire")
        if not 1 <= message.value <= 0xFFFFFFFF:
            raise ValueError(f"{key}: {model}'s {message.field} {message.value} is not a type_id — "
                             f"1 to 4294967295 (a u32 on the wire)")
        if server in server_family and server_family[server][0] != message.family:
            family, other = server_family[server]
            raise ValueError(f"{key}: {model} is a {message.family}, but the '{server}' server takes {family} "
                             f"messages ({other}) — one server, one family of messages")
        server_family.setdefault(server, (message.family, key))

        ops.append({
            "name": op.get("operationId", f"handleWs{_pascal_words(server)}{model}"),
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
        raise ValueError(f"{key}: `rmq/<queue>@<exchange>/<routing key>` keys are gone — a queue is "
                         f"`rmq/<connection>/<queue>` with its `bindings:`, and each message it takes is "
                         f"`rmq/<connection>/<queue>/<Model>`")
    return rest.split("/")


def _collect_rmq_queues(spec: Dict) -> Dict[Tuple[str, str], Dict]:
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
            raise ValueError(f"{key}: '{queue}' is not a queue name (letters, digits, _ . : -)")
        if not isinstance(op, dict):
            raise ValueError(f"{key}: a queue is a mapping with its `bindings:`")
        extra = sorted(set(op) - {"bindings", "summary", "description"})
        if extra:
            raise ValueError(f"{key}: a queue holds its `bindings:` only ({', '.join(extra)}) — each message it "
                             f"takes is `rmq/<connection>/<queue>/<Model>`")
        bindings = op.get("bindings")
        if not isinstance(bindings, list) or not bindings:
            raise ValueError(f"{key}: `bindings:` lists where the queue takes messages from: "
                             f"- {{exchange: <exchange>, routingKey: <key, wildcards allowed>}}")
        out = []
        for b in bindings:
            if not isinstance(b, dict) or set(b) != {"exchange", "routingKey"} \
                    or not all(isinstance(b[k], str) and b[k] for k in ("exchange", "routingKey")):
                raise ValueError(f"{key}: a binding is {{exchange: <exchange>, routingKey: <key>}}, not {b!r}")
            if not _RMQ_NAME.fullmatch(b["exchange"]):
                raise ValueError(f"{key}: '{b['exchange']}' is not an exchange name")
            out.append((b["exchange"], b["routingKey"]))
        queues[(connection, queue)] = {"key": key, "connection": connection, "queue": queue, "bindings": out,
                                       "messages": [], "field": ""}
    return queues


def _collect_rmq_operations(spec: Dict, messages: Optional[Dict[str, MessageType]] = None,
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
        queues = _collect_rmq_queues(spec)
    ops: List[Dict] = []
    for key, op in spec.items():
        if not isinstance(key, str) or not key.startswith("rmq/"):
            continue
        parts = _rmq_split(key)
        if len(parts) == 2:
            continue
        if len(parts) != 3:
            raise ValueError(f"{key}: a RabbitMQ message is `rmq/<connection>/<queue>/<Model>` "
                             f"(the queue itself is `rmq/<connection>/<queue>`)")
        connection, queue, model = parts
        connection = resolve(resources, "rabbitmq", connection, "the key's <connection>", key)
        q = queues.get((connection, queue))
        if q is None:
            raise ValueError(f"{key}: there is no queue `rmq/{connection}/{queue}` — declare it with its `bindings:`")
        if not _WS_MODEL.fullmatch(model):
            raise ValueError(f"{key}: '{model}' must be the message's model name (PascalCase)")
        if not isinstance(op, dict):
            raise ValueError(f"{key}: a RabbitMQ message is a mapping")
        if "connection" in op:
            raise ValueError(f"{key}: `connection:` belongs in the key (`rmq/<connection>/<queue>/<Model>`), "
                             f"not in the handler")
        body_model = _first_json_model(op.get("parameters") or [])
        if body_model is not None and body_model != model:
            raise ValueError(f"{key}: parameters name {body_model}, but the key names {model}: they must be the same model")
        info = model_info(spec, model)
        if info is None and _SPEC_PATH_KEY in spec:
            raise ValueError(f"{key}: {model} is not a model of the protocol")

        response = op.get("response")
        response_model = exchange = routing_key = None
        response_connection = connection
        if response is not None:
            if not isinstance(response, dict):
                raise ValueError(f"{key}: `response:` is {{exchange, routingKey, application/json: <Model>}}")
            response_model = _first_json_model(response)
            exchange, routing_key = response.get("exchange"), response.get("routingKey")
            if not response_model or not exchange or not routing_key:
                raise ValueError(f"{key}: `response:` needs `exchange:`, `routingKey:` and the model "
                                 f"(`application/json: <Model>`)")
            if not _RMQ_EXACT_KEY.fullmatch(str(routing_key)):
                raise ValueError(f"{key}: response routingKey '{routing_key}' must be an exact key — a message "
                                 f"is published on one key, no * or #")
            if response.get("connection") is not None:
                response_connection = resolve(resources, "rabbitmq", response["connection"],
                                              "response.connection", key)
        response_info = model_info(spec, response_model) if response_model else None

        q["messages"].append((model, key))
        ops.append({
            "name": op.get("operationId", f"handleRmq{_pascal_words(queue)}{model}"),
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
            raise ValueError(f"{q['key']}: the queue takes no messages — add `rmq/{q['connection']}/{q['queue']}/<Model>`")
        typed = [(m, k, messages.get(m)) for m, k in q["messages"]]
        if len(typed) == 1 and (typed[0][2] is None or typed[0][2].value is None):
            continue
        family = None
        for model, key, message in typed:
            if message is None:
                raise ValueError(f"{key}: the queue {q['queue']} takes {len(typed)} messages, so they are one family "
                                 f"— derive {model} from a base with a `unique: override` field and fix it with `const:`")
            if message.value is None:
                raise ValueError(f"{key}: {model} leaves {message.field} open — fix it in its spec "
                                 f"(`{message.field}: {{const: …}}`); it tells the queue's messages apart")
            if family is None:
                family = (message.family, model)
            elif message.family != family[0]:
                raise ValueError(f"{key}: {model} is a {message.family}, but the queue {q['queue']} takes "
                                 f"{family[0]} messages ({family[1]}) — one queue, one family of messages")
            q["field"] = message.field
            by_key[key]["discriminator"] = json.dumps(message.value, ensure_ascii=False)
            by_key[key]["field"] = message.field
    return ops


def _ws_key_to_filename(op: Dict) -> str:
    """Endpoint header name of a message type: ws/public/GetNote -> WsPublicGetNote."""
    return "Ws" + _pascal_words(op["server"]) + op["bodyModel"]


def _rmq_key_to_filename(op: Dict) -> str:
    """Endpoint header name: rmq/bus/demo_commands/StoreNote -> RmqDemoCommandsStoreNote."""
    return "Rmq" + _pascal_words(op["queue"]) + op["bodyModel"]


# ---------------------------------------------------------------------------
# CHRON (scheduled job) support
# ---------------------------------------------------------------------------

_DURATION_UNITS_MS = {"ms": 1, "s": 1000, "m": 60_000, "h": 3_600_000, "d": 86_400_000}


def _parse_duration_ms(text: str, key: str) -> int:
    """Parse a duration like '500ms', '30s', '5m', '2h', '1d' into milliseconds."""
    m = re.fullmatch(r"\s*(\d+)\s*(ms|s|m|h|d)\s*", str(text))
    if not m:
        raise ValueError(
            f"chron job '{key}': invalid duration '{text}' "
            f"(use e.g. 500ms, 30s, 5m, 2h, 1d)"
        )
    value = int(m.group(1)) * _DURATION_UNITS_MS[m.group(2)]
    if value <= 0:
        raise ValueError(f"chron job '{key}': duration '{text}' must be greater than zero")
    return value


def _validate_cron_field(field: str, lo: int, hi: int, key: str, expr: str) -> None:
    """Validate a single cron field against [lo, hi]. Raises on malformed input."""
    field = field.strip()
    if field == "":
        raise ValueError(f"chron job '{key}': empty field in cron '{expr}'")
    for token in field.split(","):
        token = token.strip()
        if token == "":
            raise ValueError(f"chron job '{key}': empty list element in cron '{expr}'")
        base, _, step_s = token.partition("/")
        base = base.strip()
        if step_s != "":
            if not step_s.strip().isdigit() or int(step_s) <= 0:
                raise ValueError(f"chron job '{key}': invalid step '{step_s}' in cron '{expr}'")
        if base == "*":
            continue
        if "-" in base:
            a_s, _, b_s = base.partition("-")
            a_s, b_s = a_s.strip(), b_s.strip()
            if not (a_s.lstrip("-").isdigit() and b_s.lstrip("-").isdigit()):
                raise ValueError(f"chron job '{key}': invalid range '{base}' in cron '{expr}'")
            a, b = int(a_s), int(b_s)
        else:
            if not base.lstrip("-").isdigit():
                raise ValueError(f"chron job '{key}': invalid value '{base}' in cron '{expr}'")
            a = b = int(base)
        # day-of-week allows 7 as an alias for Sunday (0)
        check_hi = hi + 1 if (lo, hi) == (0, 6) else hi
        if a < lo or b > check_hi or a > b:
            raise ValueError(
                f"chron job '{key}': value '{base}' out of range [{lo},{hi}] in cron '{expr}'"
            )


def _validate_cron(expr: str, key: str) -> str:
    """Validate a 5-field cron expression. Returns the normalized string."""
    fields = str(expr).split()
    if len(fields) != 5:
        raise ValueError(
            f"chron job '{key}': cron must have exactly 5 fields "
            f"(minute hour day-of-month month day-of-week), got '{expr}'"
        )
    ranges = [(0, 59), (0, 23), (1, 31), (1, 12), (0, 6)]
    for f, (lo, hi) in zip(fields, ranges):
        _validate_cron_field(f, lo, hi, key, expr)
    return " ".join(fields)


def _collect_chron_operations(spec: Dict) -> List[Dict]:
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
            raise ValueError(
                f"chron job '{key}' must define a 'schedule' mapping with 'every' or 'cron'"
            )
        every = schedule.get("every")
        cron = schedule.get("cron")
        run_on_start = bool(schedule.get("runOnStart", False))

        if every is not None and cron is not None:
            raise ValueError(f"chron job '{key}': 'every' and 'cron' are mutually exclusive")
        if every is None and cron is None:
            raise ValueError(f"chron job '{key}': schedule must specify either 'every' or 'cron'")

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


def _chron_key_to_filename(job: str) -> str:
    """Convert a chron job name to a PascalCase filename prefix.

    Examples:
      factor_percent_refresh -> ChronFactorPercentRefresh
      cache.warmup         -> ChronCacheWarmup
    """
    parts = [p for p in re.split(r"[^0-9A-Za-z]+", job) if p]
    return "Chron" + "".join(p.capitalize() for p in parts)


def generate_ws_endpoint_header(spec: Dict, op: Dict) -> str:
    """Generate WS endpoint header."""
    service_name = spec.get("name")
    op_id = op["name"]
    path = op["path"]
    body_model = op.get("bodyModel")
    response_model = op.get("responseModel")

    lines = [
        "#pragma once",
        "",
        f"// Auto-generated WS endpoint header for {service_name} — DO NOT EDIT",
        f"// Spec: {op['key']} — message type {op['typeId']} on WebSocket server '{op['server']}' ({path})",
        "",
        f'#include "generated/cpp/service/{service_name}/{service_name}.hpp"',
        '#include <boxpp/service/WsRoutes.hpp>',
        '#include <boxpp/service/WsResult.hpp>',
    ]
    if body_model:
        lines.append(f'#include "generated/cpp/models/requests/{body_model}.hpp"')
        lines.append(f'#include "generated/cpp/models/requests/{body_model}Validator.hpp"')
    if response_model:
        lines.append(f'#include "generated/cpp/models/{response_model}.hpp"')
        lines.append(f'#include "generated/cpp/models/{response_model}Validator.hpp"')
    lines.append('#include <boxpp/adapters/json/nlohmann/nlohmann_writer.hpp>')
    lines += [
        "",
        f"// Endpoint identifier for {op_id}",
        f"#define BOXPP_CURRENT_WS_ENDPOINT {op_id}",
    ]
    if response_model:
        lines += [
            "",
            f"// Response type for this endpoint",
            f"#define BOXPP_ENDPOINT_{op_id}_RESPONSE_TYPE      {response_model}",
            f"#define BOXPP_ENDPOINT_{op_id}_RESPONSE_VALIDATOR {response_model}Validator",
        ]
    lines += [
        "",
        f"// Response content type",
        f'#define BOXPP_ENDPOINT_{op_id}_RESPONSE_MIME "application/json"',
        "",
        f"// The WebSocket server (resources.websocket) and its URL path, /<server>",
        f'#define BOXPP_WS_ENDPOINT_{op_id}_PATH "{path}"',
        f'#define BOXPP_WS_ENDPOINT_{op_id}_SERVER "{op["server"]}"',
        "",
        f"// The message's type_id in the envelope: `{op['typeField']}: const {op['typeId']}` in the "
        f"{op['bodyModel']} spec ({op['family']} family)",
        f"#define BOXPP_WS_ENDPOINT_{op_id}_TYPE_ID {op['typeId']}",
        "",
        f"// For logs",
        f'#define BOXPP_WS_ENDPOINT_{op_id}_LABEL "{op["server"]}/{op["bodyModel"]}"',
        "",
    ]
    return "\n".join(lines)


def generate_rmq_endpoint_header(spec: Dict, op: Dict) -> str:
    """A RabbitMQ endpoint header: the queue, how its message is told apart, the response."""
    service_name = spec.get("name")
    op_id = op["name"]
    body_model = op["bodyModel"]
    response_model = op.get("responseModel")
    lines = [
        "#pragma once",
        "",
        f"// Auto-generated RMQ endpoint header for {service_name} — DO NOT EDIT",
        f"// Spec: {op['key']} — the {body_model} message on queue '{op['queue']}' (connection '{op['connection']}')",
        "",
        f'#include "generated/cpp/service/{service_name}/{service_name}.hpp"',
        '#include <boxpp/service/RmqRoutes.hpp>',
        '#include <boxpp/service/RmqResult.hpp>',
        f'#include "generated/cpp/models/{op["include"]}.hpp"',
        f'#include "generated/cpp/models/{op["include"]}Validator.hpp"',
    ]
    if response_model:
        lines.append(f'#include "generated/cpp/models/{op["responseInclude"]}.hpp"')
        lines.append(f'#include "generated/cpp/models/{op["responseInclude"]}Validator.hpp"')
    lines += [
        '#include <boxpp/adapters/json/nlohmann/nlohmann_writer.hpp>',
        "",
        f"#define BOXPP_CURRENT_ENDPOINT {op_id}",
        "",
        "// The connection (resources.rabbitmq) and queue it is consumed from — the key's <connection>/<queue>",
        f'#define BOXPP_ENDPOINT_{op_id}_CONNECTION "{op["connection"]}"',
        f'#define BOXPP_ENDPOINT_{op_id}_QUEUE "{op["queue"]}"',
    ]
    if op["discriminator"]:
        lines += [
            f"// The queue's messages are told apart by the body's `{op['field']}`: {body_model}'s const, as JSON",
            f"#define BOXPP_ENDPOINT_{op_id}_DISCRIMINATOR {_cpp_str(op['discriminator'])}",
        ]
    else:
        lines += [
            "// The queue takes this one message: no field tells it apart",
            f'#define BOXPP_ENDPOINT_{op_id}_DISCRIMINATOR ""',
        ]
    lines.append(f'#define BOXPP_ENDPOINT_{op_id}_LABEL "{op["label"]}"')
    if response_model:
        lines += [
            "",
            f"// The response: published on {op['exchange']} / {op['routingKey']} (connection '{op['responseConnection']}')",
            f"#define BOXPP_ENDPOINT_{op_id}_RESPONSE_TYPE {response_model}",
            f"#define BOXPP_ENDPOINT_{op_id}_RESPONSE_VALIDATOR {response_model}Validator",
            f'#define BOXPP_ENDPOINT_{op_id}_RESPONSE_MIME "application/json"',
            f'#define BOXPP_ENDPOINT_{op_id}_RESPONSE_CONNECTION "{op["responseConnection"]}"',
            f'#define BOXPP_ENDPOINT_{op_id}_RESPONSE_EXCHANGE "{op["exchange"]}"',
            f'#define BOXPP_ENDPOINT_{op_id}_RESPONSE_ROUTING_KEY "{op["routingKey"]}"',
        ]
    else:
        lines += [
            "",
            "// No `response:` — the handler returns boxpp::RmqAck (ok / error); nothing is published",
            f"#define BOXPP_ENDPOINT_{op_id}_RESPONSE_TYPE void",
            f"#define BOXPP_ENDPOINT_{op_id}_RESPONSE_VALIDATOR void",
            f'#define BOXPP_ENDPOINT_{op_id}_RESPONSE_CONNECTION ""',
            f'#define BOXPP_ENDPOINT_{op_id}_RESPONSE_EXCHANGE ""',
            f'#define BOXPP_ENDPOINT_{op_id}_RESPONSE_ROUTING_KEY ""',
        ]
    lines.append("")
    return "\n".join(lines)


def _rmq_queue_table(spec: Dict) -> str:
    """The queues for BOXPP_BIND_REGISTERED_RMQ_ROUTES: connection, queue, field, bindings."""
    queues = _collect_rmq_queues(spec)
    _collect_rmq_operations(spec, queues=queues)  # fills each queue's messages and field
    rows = []
    for q in queues.values():
        bindings = ", ".join(f'{{ "{e}", "{k}" }}' for e, k in q["bindings"])
        rows.append(f'    {{ "{q["connection"]}", "{q["queue"]}", "{q["field"]}", {{ {bindings} }} }},')
    return "\n".join(rows)


def generate_chron_endpoint_header(spec: Dict, op: Dict) -> str:
    """Generate a CHRON (scheduled job) endpoint header."""
    service_name = spec.get("name")
    op_id = op["name"]
    job = op["job"]
    every_ms = op.get("everyMs", 0)
    cron_expr = op.get("cron", "")
    run_on_start = "true" if op.get("runOnStart") else "false"

    if cron_expr:
        schedule_comment = f"cron: \"{cron_expr}\" (UTC, minute resolution)"
    else:
        schedule_comment = f"every {every_ms} ms"

    lines = [
        "#pragma once",
        "",
        f"// Auto-generated CHRON endpoint header for {service_name} — DO NOT EDIT",
        f"// Spec: chron/{job}",
        f"// Schedule: {schedule_comment}"
        + (", runOnStart" if op.get("runOnStart") else ""),
        "",
        f'#include "generated/cpp/service/{service_name}/{service_name}.hpp"',
        '#include <boxpp/service/ChronRoutes.hpp>',
        '#include <boxpp/service/ChronResult.hpp>',
        '#include <boxpp/service/ChronScheduler.hpp>',
        "",
        f"// Endpoint identifier for {op_id}",
        f"#define BOXPP_CURRENT_CHRON_ENDPOINT {op_id}",
        "",
        f"// Job name (used in logs and as the scheduler key)",
        f'#define BOXPP_CHRON_ENDPOINT_{op_id}_NAME "{job}"',
        "",
        f"// Schedule — interval in milliseconds (0 when a cron expression is used)",
        f"#define BOXPP_CHRON_ENDPOINT_{op_id}_EVERY_MS {every_ms}ULL",
        "",
        f"// Schedule — cron expression (empty string when an interval is used)",
        f'#define BOXPP_CHRON_ENDPOINT_{op_id}_CRON "{cron_expr}"',
        "",
        f"// Run once immediately after the scheduler starts",
        f"#define BOXPP_CHRON_ENDPOINT_{op_id}_RUN_ON_START {run_on_start}",
        "",
    ]
    return "\n".join(lines)


# ---------------------------------------------------------------------------
# TELEGRAM BOT support
# ---------------------------------------------------------------------------


_TG_COMMAND = re.compile(r"[a-z0-9_]{1,32}")


def _tg_usage(command: str, args, rest_of_line: bool) -> str:
    """"/refund <order_id> <reason…>" — the reply to arguments that do not validate."""
    words = [f"<{name}{'…' if rest_of_line and i == len(args) - 1 else ''}>" for i, (name, _) in enumerate(args)]
    return " ".join(([f"/{command}"] if command else []) + words)


def _collect_tgbot_operations(spec: Dict, messages: Optional[Dict[str, MessageType]] = None) -> List[Dict]:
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
            raise ValueError(f"{key}: `tgbot/command/…` and `tgbot/message/…` are gone — a command is a message "
                             f"of the bot's family (`tgbot/<bot>/<Model>`), plain text is `tgbot/<bot>/text`")
        if len(parts) != 2:
            raise ValueError(f"{key}: a Telegram message type is `tgbot/<bot>/<Model>` (or `tgbot/<bot>/text` for "
                             f"plain text) — <bot> a resources.tgbot name")
        bot, model = parts
        bot = resolve(resources, "tgbot", bot, "the key's <bot>", key)
        if not isinstance(op, dict):
            raise ValueError(f"{key}: a Telegram message type is a mapping")
        if "bot" in op:
            raise ValueError(f"{key}: `bot:` belongs in the key (`tgbot/<bot>/<Model>`), not in the handler")
        sss = [p["application/sss"] for p in (op.get("parameters") or [])
               if isinstance(p, dict) and "application/sss" in p]
        param_model = sss[0] if sss else None

        if model == "text":
            info = model_info(spec, param_model) if param_model else None
            if param_model and info is None:
                raise ValueError(f"{key}: {param_model} is not a model of the protocol")
            if param_model in messages:
                raise ValueError(f"{key}: {param_model} is a {messages[param_model].family} message, told apart by "
                                 f"its {messages[param_model].field} — plain text takes a model of no family")
            args = info.args if info else ()
            rest = bool(args) and args[-1][1]
            ops.append({
                "name": op.get("operationId", f"handleTg{_pascal_words(bot)}Text"),
                "key": key, "bot": bot, "kind": "text", "command": "", "model": param_model,
                "description": "", "usage": _tg_usage("", args, rest) if info else "",
                "restOfLine": rest, "include": info.include if info else "",
            })
            continue

        if not _WS_MODEL.fullmatch(model):
            raise ValueError(f"{key}: '{model}' must be the message's model name (PascalCase), or `text`")
        if param_model is not None and param_model != model:
            raise ValueError(f"{key}: parameters name {param_model}, but the key names {model}: they must be the same model")
        message = messages.get(model)
        if message is None:
            raise ValueError(f"{key}: {model} is not a message — derive it from the bot's family base (a model with "
                             f"a field like `command: {{type: string, unique: override}}`) and fix that field with "
                             f"`const: <command>`")
        if message.kind != "string":
            raise ValueError(f"{key}: {model} is a {message.family}, whose messages are told apart by an integer "
                             f"({message.field}) — a Telegram message is told apart by its command, a string field")
        if message.value is None:
            raise ValueError(f"{key}: {model} leaves {message.field} open — fix it in its spec "
                             f"(`{message.field}: {{const: <command>}}`)")
        command = str(message.value)
        if not _TG_COMMAND.fullmatch(command):
            raise ValueError(f"{key}: '{command}' is not a Telegram command — 1 to 32 of a-z, 0-9 and _ "
                             f"(add `pattern: \"^[a-z0-9_]{{1,32}}$\"` to {message.family}.{message.field})")
        if bot in bot_family and bot_family[bot][0] != message.family:
            family, other = bot_family[bot]
            raise ValueError(f"{key}: {model} is a {message.family}, but the '{bot}' bot takes {family} "
                             f"messages ({other}) — one bot, one family of messages")
        bot_family.setdefault(bot, (message.family, key))
        if not message.description:
            raise ValueError(f"{key}: {model} needs a `description:` — it is /{command}'s text in the bot's menu")
        if len(message.description) > 256:
            raise ValueError(f"{key}: {model}'s description is {len(message.description)} characters — the bot "
                             f"menu takes at most 256")
        rest = bool(message.args) and message.args[-1][1]
        ops.append({
            "name": op.get("operationId", f"handleTg{_pascal_words(bot)}{model}"),
            "key": key, "bot": bot, "kind": "command", "command": command, "model": model,
            "description": message.description, "usage": _tg_usage(command, message.args, rest),
            "restOfLine": rest, "include": message.include,
        })
    return ops


def _tgbot_key_to_filename(op: Dict) -> str:
    """Endpoint header name: tgbot/main/Echo -> TgMainEcho, tgbot/main/text -> TgMainText."""
    return "Tg" + _pascal_words(op["bot"]) + (op["model"] if op["kind"] == "command" else "Text")


def _cpp_str(text: str) -> str:
    return json.dumps(text, ensure_ascii=False)


def generate_tgbot_endpoint_header(spec: Dict, op: Dict) -> str:
    """A Telegram endpoint header: the bot, the command and its menu text, the usage."""
    service_name = spec.get("name")
    op_id = op["name"]
    includes = [
        f'#include "generated/cpp/service/{service_name}/{service_name}.hpp"',
        '#include <boxpp/service/TgBotRoutes.hpp>',
    ]
    # The macro parses the text into <Model> via <Model>Validator, outside the handler body.
    if op["model"]:
        includes.append(f'#include "generated/cpp/models/{op["include"]}.hpp"')
        includes.append(f'#include "generated/cpp/models/{op["include"]}Validator.hpp"')
    what = (f"/{op['command']} — the {op['model']} message" if op["kind"] == "command"
            else "plain text (not a command)" + (f", parsed into {op['model']}" if op["model"] else ""))
    label = f"{op['bot']}/{op['model'] if op['kind'] == 'command' else 'text'}"
    lines = [
        "#pragma once",
        "",
        f"// Auto-generated Telegram endpoint header for {service_name} — DO NOT EDIT",
        f"// Spec: {op['key']} — {what} on bot '{op['bot']}'",
        "",
        *includes,
        "",
        f"#define BOXPP_CURRENT_TG_ENDPOINT {op_id}",
        "",
        "// The bot (resources.tgbot) — the <bot> of the key",
        f'#define BOXPP_TG_ENDPOINT_{op_id}_BOT "{op["bot"]}"',
        "// The command without '/' (the model's const); empty for the plain-text handler",
        f'#define BOXPP_TG_ENDPOINT_{op_id}_COMMAND "{op["command"]}"',
        "// The command's text in the bot's menu (the model's description)",
        f"#define BOXPP_TG_ENDPOINT_{op_id}_DESCRIPTION {_cpp_str(op['description'])}",
        "// Shown with the error when the arguments do not validate",
        f"#define BOXPP_TG_ENDPOINT_{op_id}_USAGE {_cpp_str(op['usage'])}",
        "// Whether the last field (a string) takes the rest of the line",
        f"#define BOXPP_TG_ENDPOINT_{op_id}_REST_OF_LINE {'true' if op['restOfLine'] else 'false'}",
        f'#define BOXPP_TG_ENDPOINT_{op_id}_LABEL "{label}"',
        "",
    ]
    return "\n".join(lines)


def generate_header(spec: Dict) -> str:
    """Generate C++ service header from specification."""
    service_name = spec.get("name")
    if not service_name:
        raise ValueError("Service specification must include 'name'")
    
    base_include = spec.get("baseInclude")
    base_include_line = f'#include "{base_include}"' if base_include else "#include <boxpp/service/HttpService.hpp>"
    base_class = spec.get("baseClass", "HttpServiceBase")
    
    operations = _collect_operations(spec)
    if not operations:
        raise ValueError("No operations found in service specification")
    
    # Collect models for forward declarations
    body_models = sorted({op["bodyModel"] for op in operations if op.get("bodyModel")})
    header_models = sorted({op["headersModel"] for op in operations if op.get("headersModel")})
    multipart_models = sorted({op["multipartModel"] for op in operations if op.get("multipartModel")})
    query_models = sorted({op["queryModel"] for op in operations if op.get("queryModel")})
    path_models = sorted({op["pathModel"] for op in operations if op.get("pathModel")})
    all_models = sorted(set(body_models + header_models + multipart_models + query_models + path_models))
    
    forward_decls = "".join(f"class {m};\n" for m in all_models)
    if forward_decls:
        forward_decls += "\n"
    
    # Generate method declarations
    method_decls: List[str] = []
    for op in operations:
        name = op["name"]
        kind = op["kind"]
        body_model = op.get("bodyModel")
        headers_model = op.get("headersModel")
        multipart_model = op.get("multipartModel")
        query_model = op.get("queryModel")
        path_model = op.get("pathModel")
        
        if kind == "headers_with_path":
            method_decls.append(
                f"  void {name}(const {headers_model}&, const {path_model}&, "
                f"Pistache::Http::ResponseWriter response);"
            )
        elif kind == "path_only":
            method_decls.append(
                f"  void {name}(const {path_model}&, "
                f"Pistache::Http::ResponseWriter response);"
            )
        elif kind == "headers_with_multipart_and_query":
            method_decls.append(
                f"  void {name}(const {headers_model}&, const {multipart_model}&, "
                f"const {query_model}&, Pistache::Http::ResponseWriter response);"
            )
        elif kind == "model_with_headers_and_multipart":
            method_decls.append(
                f"  void {name}(const {headers_model}&, const {body_model}&, "
                f"const {multipart_model}&, Pistache::Http::ResponseWriter response);"
            )
        elif kind == "headers_with_multipart":
            method_decls.append(
                f"  void {name}(const {headers_model}&, const {multipart_model}&, "
                f"Pistache::Http::ResponseWriter response);"
            )
        elif kind == "model_with_headers":
            method_decls.append(
                f"  void {name}(const {headers_model}&, const {body_model}&, "
                f"Pistache::Http::ResponseWriter response);"
            )
        elif kind == "model":
            method_decls.append(
                f"  void {name}(const Pistache::Rest::Request&, const {body_model}&, "
                f"Pistache::Http::ResponseWriter response);"
            )
        else:
            method_decls.append(
                f"  void {name}(const Pistache::Rest::Request&, "
                f"Pistache::Http::ResponseWriter response);"
            )
    
    methods_block = "\n".join(method_decls)

    # Route-setup overrides for the kinds the service declares resources of
    resources = load_resources(spec, str(service_name))
    has_chron = any(isinstance(k, str) and k.startswith("chron/") for k in spec)
    extra_setup = ""
    for kind, hook in (("http", "setupHttpRoutes"), ("rabbitmq", "setupRmqRoutes"),
                       ("websocket", "setupWsRoutes"), ("tgbot", "setupTgBotRoutes")):
        if resources[kind]:
            extra_setup += f"  void {hook}() override;\n"
    if has_chron:
        extra_setup += "  void setupChronRoutes() override;\n"

    accessors_block = _resource_accessors(resources, str(service_name))

    return f"""// Auto-generated by service_code_generator v{__version__} — DO NOT EDIT
#pragma once

{base_include_line}
#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/Resources.hpp>
#include \"generated/cpp/settings/Settings.hpp\"
#include <memory>

{forward_decls}class {service_name} : public boxpp::BaseService {{
 public:
  explicit {service_name}(Settings::CPtr settings);

  /// The resources the spec declares (`resources:`); BaseService::start()
  /// requires a settings entry for each of them, and nothing else.
  static const boxpp::DeclaredResources& declaredResources();

{accessors_block}
{extra_setup}
{methods_block}

 protected:
  bool onInit() override;
  void onShutdown() override;
}};
"""


def _resource_accessors(resources: Dict[str, List[str]], service_name: str) -> str:
    """One typed accessor per declared resource: notesPostgres() → getPostgres("notes")."""
    lines: List[str] = []
    seen: Dict[str, str] = {}
    for kind, (cpp_type, _suffix, getter) in KINDS.items():
        names = resources[kind]
        if not names:
            continue
        lines.append(f"  // resources.{kind}")
        for name in names:
            acc = accessor_name(name, kind)
            if acc in seen:
                raise ValueError(f"{service_name}: resources {seen[acc]} and {kind} '{name}' both make the "
                                 f"accessor {acc}() — rename one")
            seen[acc] = f"{kind} '{name}'"
            lines.append(f'  {cpp_type}& {acc}() const {{ return {getter}("{name}"); }}')
    return "\n".join(lines) + ("\n" if lines else "")


def _cpp_string_list(names: List[str]) -> str:
    return "{" + ", ".join(f'"{n}"' for n in names) + "}"


def generate_impl(spec: Dict) -> str:
    """Generate minimal C++ service implementation file."""
    service_name = spec.get("name")
    if not service_name:
        raise ValueError("Service specification must include 'name'")

    resources = load_resources(spec, str(service_name))
    has_chron = any(isinstance(k, str) and k.startswith("chron/") for k in spec)

    extra_includes = ""
    if resources["rabbitmq"]:
        extra_includes += '#include <boxpp/service/RmqRoutes.hpp>\n'
    if resources["websocket"]:
        extra_includes += '#include <boxpp/service/WsRoutes.hpp>\n'
    if has_chron:
        extra_includes += '#include <boxpp/service/ChronRoutes.hpp>\n'
    if resources["tgbot"]:
        extra_includes += '#include <boxpp/service/TgBotRoutes.hpp>\n'

    extra_context = ""
    if resources["rabbitmq"]:
        extra_context += f"BOXPP_RMQ_ROUTES_CONTEXT({service_name})\n"
    if resources["websocket"]:
        extra_context += f"BOXPP_WS_ROUTES_CONTEXT({service_name})\n"
    if has_chron:
        extra_context += f"BOXPP_CHRON_ROUTES_CONTEXT({service_name})\n"
    if resources["tgbot"]:
        extra_context += f"BOXPP_TG_ROUTES_CONTEXT({service_name})\n"

    declared = ",\n".join(f"      .{kind} = {_cpp_string_list(resources[kind])}" for kind in KINDS)

    extra_setup = ""
    if resources["http"]:
        extra_setup += f"""
void {service_name}::setupHttpRoutes() {{
  // Each endpoint is bound to the HTTP server its spec names (`server:`).
  using namespace Pistache::Rest;
  for (const auto& boxppServerName_ : declaredResources().http) {{
    BOXPP_BIND_REGISTERED_HTTP_ROUTES({service_name}, getHttpServer(boxppServerName_).getRouter(), boxppServerName_);
  }}
}}
"""
    if resources["rabbitmq"]:
        extra_setup += f"""
void {service_name}::setupRmqRoutes() {{
  // One consumer per queue (rmq/<connection>/<queue>): declared, bound as its
  // spec says, dispatching each message by the queue's family field.
  BOXPP_BIND_REGISTERED_RMQ_ROUTES({service_name}, (std::vector<boxpp::RmqQueueDef>{{
{_rmq_queue_table(spec)}
  }}));
}}
"""
    if resources["websocket"]:
        extra_setup += f"""
void {service_name}::setupWsRoutes() {{
  // Each handler is served on the WebSocket server its spec names (`server:`).
  BOXPP_BIND_REGISTERED_WS_ROUTES({service_name});
}}
"""
    if resources["tgbot"]:
        extra_setup += f"""
void {service_name}::setupTgBotRoutes() {{
  // Each handler belongs to the bot its key names (`tgbot/<bot>/<Model>`).
  BOXPP_BIND_REGISTERED_TG_ROUTES({service_name});
}}
"""
    if has_chron:
        extra_setup += f"""
void {service_name}::setupChronRoutes() {{
  BOXPP_BIND_REGISTERED_CHRON_ROUTES({service_name});
}}
"""

    return f"""#include "generated/cpp/service/{service_name}/{service_name}.hpp"
#include "generated/cpp/settings/Settings.hpp"
#include "settings/BaseSettings.hpp"
#include "settings/HttpSettings.hpp"

#include <boxpp/service/HttpRoutes.hpp>
{extra_includes}
{service_name}::{service_name}(Settings::CPtr settings)
    : BaseService(std::move(settings), declaredResources()) {{}}

const boxpp::DeclaredResources& {service_name}::declaredResources() {{
  static const boxpp::DeclaredResources declared{{
{declared},
  }};
  return declared;
}}

BOXPP_ROUTES_CONTEXT({service_name})
{extra_context}{extra_setup}"""


def _model_include(spec: Dict, model: str, fallback_dir: str = "") -> str:
    """generated/cpp/models/<…>: where the model's spec is under models/ (or the old guess without a spec path)."""
    info = model_info(spec, model)
    if info is not None:
        return info.include
    return f"{fallback_dir}/{model}" if fallback_dir else model


def generate_endpoint_header(spec: Dict, operation: Dict) -> str:
    """An HTTP endpoint header: the server, method and path, auth, the models."""
    service_name = spec.get("name")
    op_name = operation["name"]
    kind = operation["kind"]
    auth_type = operation.get("authType")

    includes = [
        f'#include "generated/cpp/service/{service_name}/{service_name}.hpp"',
        '#include <boxpp/service/HttpRoutes.hpp>',
        '#include <boxpp/service/HttpResult.hpp>',
        '#include <boxpp/adapters/pistache/pistache_header_reader.hpp>',
        '#include <boxpp/adapters/pistache/url_params_reader.hpp>',
        '#include <boxpp/adapters/pistache/pistache_form_data_reader.hpp>',
    ]
    if auth_type:
        includes.append('#include "settings/BaseSettings.hpp"')
    if auth_type == "jwt":
        includes.append('#include <boxpp/service/JwtAuthorization.hpp>')
    if operation.get("headersModel"):
        includes.append(f'#include "generated/cpp/service/http_headers/{operation["headersModel"]}.hpp"')
    for field, fallback in (("queryModel", "requests"), ("pathModel", "requests"), ("multipartModel", ""),
                            ("bodyModel", "requests")):
        model = operation.get(field)
        if model:
            rel = _model_include(spec, model, fallback if (field != "bodyModel" or "Request" in model) else "")
            includes.append(f'#include "generated/cpp/models/{rel}.hpp"')
            includes.append(f'#include "generated/cpp/models/{rel}Validator.hpp"')
            if field == "bodyModel" and operation.get("consumes") == "application/x-protobuf":
                includes.append(f'#include "generated/cpp/models/{rel}.pb.h"')
    if kind != "simple":
        includes.append('#include "generated/cpp/service/ProtobufBindings.hpp"')
    includes.append('#include <boxpp/adapters/json/nlohmann/nlohmann_writer.hpp>')
    response_model = operation.get("responseModel")
    if response_model:
        rel = _model_include(spec, response_model)
        includes.append(f'#include "generated/cpp/models/{rel}.hpp"')
        includes.append(f'#include "generated/cpp/models/{rel}Validator.hpp"')

    # Remove duplicates while preserving order
    seen = set()
    unique_includes = []
    for inc in includes:
        if inc not in seen:
            seen.add(inc)
            unique_includes.append(inc)
    
    header_content = "// Auto-generated by service_code_generator v{__version__} — DO NOT EDIT\n#pragma once\n\n" + "\n".join(unique_includes) + "\n"
    
    # Add endpoint identifier for authorization
    header_content += f"\n// Endpoint identifier for {op_name}\n"
    header_content += f"#define BOXPP_CURRENT_ENDPOINT {op_name}\n"

    # Where the endpoint is served: the key's server, method and path
    header_content += f"\n// Spec: {operation.get('key', '')} — served on HTTP server '{operation['server']}' (resources.http)\n"
    header_content += f'#define BOXPP_ENDPOINT_{op_name}_SERVER "{operation["server"]}"\n'
    method_enum = {"get": "Get", "post": "Post", "put": "Put", "delete": "Delete", "patch": "Patch"}[operation["method"]]
    header_content += f"#define BOXPP_ENDPOINT_{op_name}_METHOD Pistache::Http::Method::{method_enum}\n"
    header_content += "// The path as the router matches it (:name) and as the parameters are read from it ({name})\n"
    header_content += f'#define BOXPP_ENDPOINT_{op_name}_ROUTE "{operation["route"]}"\n'
    header_content += f'#define BOXPP_ENDPOINT_{op_name}_PATTERN "{operation["path"]}"\n'
    
    # Add authorization injector macro if authorization is required  
    if auth_type:
        header_content += f"\n// Authorization injector for this endpoint\n"
        # JWT and API key auth both read their keys from HttpSettings
        if auth_type in ["jwt", "api_key"]:
            header_content += f"// Automatically validates authorization using HttpSettings\n"
            header_content += f"#define BOXPP_ENDPOINT_{op_name}_AUTH_CHECK(req, res, service) \\\n"
            header_content += f"  BOXPP_AUTH_{auth_type}(req, res, service->getHttpSettings(BOXPP_ENDPOINT_{op_name}_SERVER))\n"
        else:
            header_content += f"// Automatically validates authorization using BaseSettings\n"
            header_content += f"#define BOXPP_ENDPOINT_{op_name}_AUTH_CHECK(req, res, service) \\\n"
            header_content += f"  BOXPP_AUTH_{auth_type}(req, res, service->getBaseSettings())\n"
    else:
        # No authorization required
        header_content += f"\n// No authorization required for this endpoint\n"
        header_content += f"#define BOXPP_ENDPOINT_{op_name}_AUTH_CHECK(req, res, service) /* no auth */\n"
    
    # Add response type and content type macros
    if response_model:
        header_content += f"\n// Response type for this endpoint\n"
        header_content += f"#define BOXPP_ENDPOINT_{op_name}_RESPONSE_TYPE {response_model}\n"
        header_content += f"#define BOXPP_ENDPOINT_{op_name}_RESPONSE_VALIDATOR {response_model}Validator\n"
    
    produces = operation.get("produces", "application/json")
    header_content += f"\n// Response content type from produces specification\n"
    header_content += f'#define BOXPP_ENDPOINT_{op_name}_RESPONSE_MIME "{produces}"\n'
    
    # Add request content type from consumes specification
    consumes = operation.get("consumes", "application/json")
    header_content += f"\n// Request content type from consumes specification\n"
    header_content += f'#define BOXPP_ENDPOINT_{op_name}_REQUEST_MIME "{consumes}"\n'
    
    # Add request body proto type if consuming protobuf, or NullProtoMessage for JSON-only endpoints
    if consumes == "application/x-protobuf":
        body_model = operation.get("bodyModel")
        if body_model:
            header_content += f"\n// Protobuf message type for request body\n"
            header_content += f"#define BOXPP_ENDPOINT_{op_name}_REQUEST_PROTO {_GENERATED_NS}::service::{body_model}\n"
    else:
        header_content += f"\n// Request body type (NullProtoMessage = JSON-only endpoint)\n"
        header_content += f"#define BOXPP_ENDPOINT_{op_name}_REQUEST_PROTO boxpp::NullProtoMessage\n"

    # Add path model type if endpoint uses path parameters
    path_model = operation.get("pathModel")
    if path_model:
        header_content += f"\n// Path parameters model for this endpoint\n"
        header_content += f"#define BOXPP_ENDPOINT_{op_name}_PATH_MODEL {path_model}\n"
        header_content += f"#define BOXPP_ENDPOINT_{op_name}_PATH_VALIDATOR {path_model}Validator\n"
    
    return header_content


def generate_protobuf_bindings(operations: List[Dict[str, str]]) -> str:
    """Generate a header that binds validated models to ProtobufMessageWriter.

    Routes serialize protobuf responses via validator.write(model, writer)
    which requires a ModelWriterBinding<Model, ProtobufMessageWriter> specialization.
    """

    def _is_request_model(model_name: str) -> bool:
        return "Request" in model_name

    protobuf_response_models: List[str] = []
    seen = set()
    for op in operations:
        if op.get("produces") != "application/x-protobuf":
            continue
        model_name = op.get("responseModel")
        if not model_name or not isinstance(model_name, str):
            continue
        if model_name in seen:
            continue
        seen.add(model_name)
        protobuf_response_models.append(model_name)

    lines: List[str] = []
    lines.append("// Auto-generated by service_code_generator v{__version__} — DO NOT EDIT\n#pragma once")
    lines.append("")
    lines.append("#include <string>")
    lines.append("#include <boxpp/adapters/protobuf/protobuf_writer.hpp>")

    for model_name in protobuf_response_models:
        if _is_request_model(model_name):
            lines.append(f'#include "generated/cpp/models/requests/{model_name}.hpp"')
            lines.append(f'#include "generated/cpp/models/requests/{model_name}Validator.hpp"')
            lines.append(f'#include "generated/cpp/models/requests/{model_name}.pb.h"')
        else:
            lines.append(f'#include "generated/cpp/models/{model_name}.hpp"')
            lines.append(f'#include "generated/cpp/models/{model_name}Validator.hpp"')
            lines.append(f'#include "generated/cpp/models/{model_name}.pb.h"')

    lines.append("")
    lines.append("namespace boxpp {")

    for model_name in protobuf_response_models:
        proto_type = f"::{_GENERATED_NS}::service::{model_name}"
        # Validated model types are generated in the global namespace.
        model_type = f"::{model_name}"
        validator_type = f"::{model_name}Validator"
        lines.append("")
        lines.append(f"template <>\nstruct ModelWriterBinding<{model_type}, ProtobufMessageWriter> {{")
        lines.append(f"  static std::string write(const {model_type}& model) {{")
        lines.append(f"    auto writeResult = {validator_type}::write<std::string>(model, \"application/x-protobuf\");")
        lines.append(f"    (void)writeResult;  // Model is guaranteed valid by construction")
        lines.append(f"    return *writeResult.data;")
        lines.append(f"  }}")
        lines.append(f"}};")

    lines.append("")
    lines.append("}  // namespace boxpp")
    lines.append("")

    return "\n".join(lines)


# C++ namespace of the project's generated protobuf messages (<ns>::service::<Message>),
# set with --namespace=<ns>. boxpp's own specs use the default.
_GENERATED_NS = "boxpp"


def _pop_namespace_arg(argv: List[str]) -> List[str]:
    """Strip `--namespace=<ns>` / `--namespace <ns>` from argv into _GENERATED_NS."""
    global _GENERATED_NS
    rest: List[str] = []
    i = 0
    while i < len(argv):
        arg = argv[i]
        if arg.startswith("--namespace="):
            _GENERATED_NS = arg.split("=", 1)[1]
        elif arg == "--namespace" and i + 1 < len(argv):
            _GENERATED_NS = argv[i + 1]
            i += 1
        else:
            rest.append(arg)
        i += 1
    return rest


def main(argv: List[str]) -> int:
    argv = _pop_namespace_arg(argv)
    if len(argv) not in (3, 4, 5):
        print("Usage: service_code_generator.py <spec.yaml> <output.hpp> [output.cpp] [endpoints_dir] [--namespace=<ns>]")
        return 1

    spec_path = Path(argv[1])
    out_hpp_path = Path(argv[2])
    out_cpp_path = Path(argv[3]) if len(argv) >= 4 else None
    endpoints_dir = Path(argv[4]) if len(argv) >= 5 else None

    spec = _load_service_spec(spec_path)

    schema_type = spec.get("type")
    if schema_type != "service":
        raise ValueError(
            f"Service specification '{spec_path.name}' must have 'type: service' "
            f"(got type={schema_type!r})"
        )

    header = generate_header(spec)

    out_hpp_path.parent.mkdir(parents=True, exist_ok=True)
    tmp_path = out_hpp_path.with_suffix(out_hpp_path.suffix + ".tmp")
    with tmp_path.open("w", encoding="utf-8") as f:
        f.write(header)
    tmp_path.replace(out_hpp_path)

    if out_cpp_path:
        impl = generate_impl(spec)
        out_cpp_path.parent.mkdir(parents=True, exist_ok=True)
        tmp_cpp_path = out_cpp_path.with_suffix(out_cpp_path.suffix + ".tmp")
        with tmp_cpp_path.open("w", encoding="utf-8") as f:
            f.write(impl)
        tmp_cpp_path.replace(out_cpp_path)

    def _method_path_to_filename(method: str, path: str) -> str:
        """Convert HTTP method and path to PascalCase filename.
        Examples:
          get, /health -> GetHealth
          post, /private/balance -> PostPrivateBalance
          post, /balance/multipart -> PostBalanceMultipart
        """
        method_cap = method.capitalize()
        path_parts = [p.capitalize() for p in path.strip("/").split("/") if p]
        return method_cap + "".join(path_parts)

    if endpoints_dir:
        endpoints_dir.mkdir(parents=True, exist_ok=True)
        operations = _collect_operations(spec)

        # Generate ProtobufBindings.hpp next to the service interface.
        protobuf_bindings_path = out_hpp_path.parent / "ProtobufBindings.hpp"
        tmp_bindings_path = protobuf_bindings_path.with_suffix(".hpp.tmp")
        with tmp_bindings_path.open("w", encoding="utf-8") as f:
            f.write(generate_protobuf_bindings(operations))
        tmp_bindings_path.replace(protobuf_bindings_path)

        for operation in operations:
            endpoint_name = _http_key_to_filename(operation)
            endpoint_header = generate_endpoint_header(spec, operation)
            endpoint_path = endpoints_dir / f"{endpoint_name}.hpp"
            tmp_endpoint_path = endpoint_path.with_suffix(endpoint_path.suffix + ".tmp")
            with tmp_endpoint_path.open("w", encoding="utf-8") as f:
                f.write(endpoint_header)
            tmp_endpoint_path.replace(endpoint_path)

        # Generate WS endpoint headers
        for ws_op in _collect_ws_operations(spec):
            ws_filename = _ws_key_to_filename(ws_op) + ".hpp"
            ws_header = generate_ws_endpoint_header(spec, ws_op)
            ws_path = endpoints_dir / ws_filename
            tmp_ws_path = ws_path.with_suffix(ws_path.suffix + ".tmp")
            with tmp_ws_path.open("w", encoding="utf-8") as f:
                f.write(ws_header)
            tmp_ws_path.replace(ws_path)

        # Generate RMQ endpoint headers
        for rmq_op in _collect_rmq_operations(spec):
            rmq_filename = _rmq_key_to_filename(rmq_op) + ".hpp"
            rmq_header = generate_rmq_endpoint_header(spec, rmq_op)
            rmq_path = endpoints_dir / rmq_filename
            tmp_rmq_path = rmq_path.with_suffix(rmq_path.suffix + ".tmp")
            with tmp_rmq_path.open("w", encoding="utf-8") as f:
                f.write(rmq_header)
            tmp_rmq_path.replace(rmq_path)

        # Generate CHRON (scheduled job) endpoint headers
        for chron_op in _collect_chron_operations(spec):
            chron_filename = _chron_key_to_filename(chron_op["job"]) + ".hpp"
            chron_header = generate_chron_endpoint_header(spec, chron_op)
            chron_path = endpoints_dir / chron_filename
            tmp_chron_path = chron_path.with_suffix(chron_path.suffix + ".tmp")
            with tmp_chron_path.open("w", encoding="utf-8") as f:
                f.write(chron_header)
            tmp_chron_path.replace(chron_path)

        # Generate Telegram bot endpoint headers (commands + message)
        for tg_op in _collect_tgbot_operations(spec):
            tg_filename = _tgbot_key_to_filename(tg_op) + ".hpp"
            tg_header = generate_tgbot_endpoint_header(spec, tg_op)
            tg_path = endpoints_dir / tg_filename
            tmp_tg_path = tg_path.with_suffix(tg_path.suffix + ".tmp")
            with tmp_tg_path.open("w", encoding="utf-8") as f:
                f.write(tg_header)
            tmp_tg_path.replace(tg_path)

    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))

