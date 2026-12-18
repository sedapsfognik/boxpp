"""The C++ HTTP client of a service: one class per HTTP server, `<Service><Server>Client.hpp`
(declared) and `.cpp` (defined).

    boxpp cpp-client <spec.yaml> -o <dir> [--models <models dir>] [--namespace <ns>] [--list]

Each endpoint is a typed method: it takes the request models' Fields, builds the models
with their validators (a value they refuse is the call's error, nothing sent), writes them the
way the server reads them, reads the response the same way, and returns its result. A boxpp
service's client returns ServiceClientResult<Response> (or ServiceClientVoidResult), which the
result macros read by boxpp's contract between services, and answers a request it refused to
send as status 400; a third party's (`third_party: true`) returns ClientResult<Response> (or
ClientVoidResult), status 0 for a refused request. A `json::optional<Model>` response is a
std::optional<Model>: empty for the server's `null`. Callers inject an HttpTransport
(CurlTransport, or a mock).

At least once (docs/proposals/OUTBOX.md), per server, beside the client:

    <C>AtLeastOnce.hpp/.cpp   what `tx.atLeastOnce(client)` returns: each endpoint with the client's
                              parameters, writing the call (boxpp::OutboxWriter) instead of sending it;
                              an `idempotent: false` endpoint (and a multipart one) is `= delete`
    <C>Sender.hpp/.cpp        a boxpp::OutboxSender: reads a stored call back into the request models
                              and sends it through the client; the verdict is boxpp::deliveryOf(status),
                              or for a 207 the service's getVerdictOf(answer)
    <C>Verdicts.hpp           only for a server with a 207 endpoint: the interface the service
                              implements, one getVerdictOf per 207 answer type
"""


import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

from boxpp_codegen.common.output import banner, write_file
from boxpp_codegen.common.naming import camel, pascal
from boxpp_codegen.spec.service import SPEC_PATH_KEY, http_operations, load_service_spec, model_info, third_party
from boxpp_codegen.spec.models import load_spec
from boxpp_codegen.spec.types import TypeRegistry, load_registry_or_exit


# ---------------------------------------------------------------------------
# Model field loading
# ---------------------------------------------------------------------------

def _load_model_fields(model_name: str, models_dir: Optional[Path]) -> List[Dict]:
    """Load properties from a model YAML file.  Returns [] if not found."""
    if not models_dir:
        return []
    # Anywhere under models/ (requests/, core/, a service's own folders): a model's name is global.
    for yaml_file in sorted(Path(models_dir).rglob(f"{model_name}.yaml")):
        spec = load_spec(yaml_file)
        props = spec.get("properties", {}) or {}
        return [{"name": name, "type": str(info.get("type", "string"))}
                for name, info in props.items()]
    return []


# ---------------------------------------------------------------------------
# Naming helpers
# ---------------------------------------------------------------------------

def _op_to_client_method(op_name: str) -> str:
    """'handleGetBuyInConfig'  ->  'getBuyInConfig'"""
    name = op_name
    if name.startswith("handle"):
        name = name[len("handle"):]
    return name[0].lower() + name[1:] if name else name


def _header_to_cpp_param(http_header: str) -> str:
    """'X-Request-Id'  ->  'xRequestId'"""
    parts = http_header.split("-")
    return parts[0].lower() + "".join(p.capitalize() for p in parts[1:])


def _extract_path_vars(path: str) -> List[str]:
    """Return variable names from URL path template: '/foo/{id}/bar' -> ['id']"""
    return re.findall(r'\{(\w+)\}', path)


def _model_path(spec: Dict, name: str) -> str:
    """generated/cpp/models/<…>: where the model's spec is under models/ (spec/service.py
    model_info), so a model in any subfolder (requests/, rmq/, core/…) is found."""
    info = model_info(spec, name)
    return info.include if info is not None else name


def _model_include(spec: Dict, name: str) -> str:
    return f'#include "generated/cpp/models/{_model_path(spec, name)}.hpp"'


def _validator_include(spec: Dict, name: str) -> str:
    return f'#include "generated/cpp/models/{_model_path(spec, name)}Validator.hpp"'


# ---------------------------------------------------------------------------
# URL building code generation
# ---------------------------------------------------------------------------

# Set by run(): the types visible to the service spec, and the generated namespace.
_type_registry: Optional[TypeRegistry] = None
_namespace = "boxpp"


def _field_to_url_text(getter: str, field_type: str) -> str:
    """C++ expression: a model field's value as URL text (percent-encoded).

    A derived type (`uuid`, `NoteId`, `timestamp`…) is unwrapped to its wire
    value first; a non-string wire value is printed as the server reads it.
    """
    base, optional = field_type, None
    if base.startswith("optional<") and base.endswith(">"):
        base, optional, getter = base[len("optional<"):-1], getter, f"(*{getter})"
    wire, root = getter, base
    if _type_registry is not None and base in _type_registry:
        wire = _type_registry.field_cpp(base, _namespace)["unwrap"].replace("{value}", getter)
        root = _type_registry.get(base).root
    if root == "string":
        text = wire
    elif root == "bool":
        text = f'std::string({wire} ? "true" : "false")'
    else:
        text = f"std::to_string({wire})"
    if optional:
        # An absent optional field leaves its path segment empty: checked before it is read.
        return f"({optional} ? urlEncode({text}) : std::string())"
    return f"urlEncode({text})"


def _url_expr(path: str,
              query_model: Optional[str],
              path_model: Optional[str],
              models_dir: Optional[Path]) -> str:
    """Return a C++ expression that evaluates to the request URL string.

    Handles:
    - Static paths:        "/admin/buy-in-config"
    - Path variables:      "/balance/" + std::to_string(queryModel.playerId())
    - Pure query strings:  "/path" + buildQueryString<M, V>(queryModel)
    - Mixed (path var + query tail): rarely needed here but handled
    """
    path_vars = _extract_path_vars(path)
    model_name = query_model or path_model
    param_name = "queryModel" if query_model else "pathModel"

    # Load field metadata so we can choose the right conversion
    field_map: Dict[str, str] = {}
    if model_name and models_dir:
        for f in _load_model_fields(model_name, models_dir):
            field_map[f["name"]] = f["type"]

    def _to_str(var_name: str) -> str:
        return _field_to_url_text(f"{param_name}.{camel(var_name)}()", field_map.get(var_name, "string"))

    if not path_vars:
        # No path substitution needed
        if query_model:
            # All fields go to query string
            return (f'std::string("{path}") + '
                    f'buildQueryString<{query_model}, {query_model}Validator>(queryModel)')
        return f'std::string("{path}")'

    # Split path by {varName} placeholders and reconstruct
    segments = re.split(r'\{(\w+)\}', path)
    # segments = [literal, varname, literal, varname, ..., literal]
    cpp_parts: List[str] = []
    substituted_vars: Set[str] = set()
    for i, seg in enumerate(segments):
        if i % 2 == 0:  # literal
            if seg:
                cpp_parts.append(f'"{seg}"')
        else:           # variable name
            substituted_vars.add(seg)
            cpp_parts.append(_to_str(seg))

    url_expr = " + ".join(cpp_parts)

    # The query model's other fields go into the query string; the ones the
    # path took are left out of it.
    remaining = [name for name in field_map if name not in substituted_vars]
    if remaining and query_model:
        in_path = ", ".join(f'"{v}"' for v in sorted(substituted_vars))
        url_expr = (f'({url_expr}) + buildQueryString<{query_model}, {query_model}Validator>'
                    f'(queryModel, {{{in_path}}})')

    return url_expr


# ---------------------------------------------------------------------------
# Per-operation C++ generation
# ---------------------------------------------------------------------------

def _make_params(op: Dict, with_defaults: bool = True) -> List[str]:
    """Build the ordered C++ parameter list for a client method. A request model is taken as its
    Fields: the client builds the model, so every caller gets the same validation in one place.

    Parameters:
        with_defaults: if True (declaration), include ``= std::nullopt`` defaults
                       for optional HTTP header arguments.  If False (definition),
                       omit defaults — C++ forbids repeating them in out-of-class
                       definitions.
    """
    params: List[str] = []
    body_model = op.get("bodyModel")
    query_model = op.get("queryModel")
    path_model = op.get("pathModel")
    multipart_model = op.get("multipartModel")
    header_names: List[str] = op.get("headerNames", [])

    if body_model:
        params.append(f"const std::vector<{body_model}::Fields>& request" if op.get("bodyArray")
                      else f"const {body_model}::Fields& request")
    if query_model:
        params.append(f"const {query_model}::Fields& query")
    if path_model:
        params.append(f"const {path_model}::Fields& path")
    if multipart_model:
        params.append(f"const {multipart_model}::Fields& multipart")
    for h in header_names:
        default = " = std::nullopt" if with_defaults else ""
        params.append(f"std::optional<std::string> {_header_to_cpp_param(h)}{default}")

    return params


def _response_type(op: Dict) -> Optional[str]:
    rm = op.get("responseModel")
    if not rm:
        return None
    if op.get("responseArray"):
        return f"std::vector<{rm}>"
    return f"std::optional<{rm}>" if op.get("responseOptional") else rm


def _result_template(spec: Dict) -> str:
    """The result a call returns: a boxpp service's, which the result macros read, or a third party's."""
    return "boxpp::ClientResult" if third_party(spec) else "boxpp::ServiceClientResult"


def _void_result(spec: Dict) -> str:
    return "boxpp::ClientVoidResult" if third_party(spec) else "boxpp::ServiceClientVoidResult"


def _refused_status(op: Dict) -> str:
    """The status of a call the client refused to send (a request its validator refused): 400, what the
    server would answer, for a boxpp service; 0, nothing sent, for a third party."""
    return op["refusedStatus"]


def _make_return_type(op: Dict) -> str:
    rt = _response_type(op)
    return f"{op['resultTemplate']}<{rt}>" if rt else op["voidResult"]


def _make_error_return(op: Dict, message: str, status: str = "response.statusCode") -> str:
    if op.get("responseModel"):
        return f"{{ nullptr, {message}, {status} }}"
    return f"{{ {message}, {status} }}"


def _gen_model(op: Dict, model: str, fields: str) -> List[str]:
    """`<fields>Model`, the model built from the parameter `<fields>` (its Fields) by its validator.
    A value the validator refuses returns the call's error, named after the parameter, with status
    0: nothing was sent."""
    error_ret = _make_error_return(op, f'"{fields}: " + {fields}Result.error.value_or("invalid")', _refused_status(op))
    return [
        f"    const boxpp::CreateResult<{model}> {fields}Result = {model}Validator::create({fields});",
        f"    if (!{fields}Result.ok() || !{fields}Result.model) {{",
        f"        return {error_ret};",
        "    }",
        f"    const {model}& {fields}Model = *{fields}Result.model;",
    ]


def _gen_model_list(op: Dict, model: str) -> List[str]:
    """`requestModels`, the list body's models built from `request` (their Fields), in order. A
    refused element returns the call's error with its index, status 0: nothing was sent."""
    error_ret = _make_error_return(
        op, '"request[" + std::to_string(index) + "]: " + itemResult.error.value_or("invalid")', _refused_status(op))
    return [
        f"    std::vector<{model}> requestModels;",
        "    requestModels.reserve(request.size());",
        "    std::uint64_t index = 0;",
        "    for (const auto& item : request) {",
        f"        const boxpp::CreateResult<{model}> itemResult = {model}Validator::create(item);",
        "        if (!itemResult.ok() || !itemResult.model) {",
        f"            return {error_ret};",
        "        }",
        "        requestModels.push_back(*itemResult.model);",
        "        ++index;",
        "    }",
    ]


def _gen_declaration(op: Dict) -> str:
    """Generate the method declaration line (inside the class body)."""
    method_name = _op_to_client_method(op["name"])
    params = _make_params(op, with_defaults=True)
    return_type = _make_return_type(op)
    http = op["method"].upper()
    path = op["path"]
    auth = op.get("auth")
    place = ("bearer" if auth["place"] == "bearer" else f"{auth['place']} {auth['name']}") if auth else ""
    comment = f"  // {http} {path}  [auth: {auth['credential'] + '(' + place + ')' if auth else 'none'}]"
    params_str = ", ".join(params)
    return f"{comment}\n  {return_type} {method_name}({params_str}) const noexcept;"


def _gen_implementation(op: Dict, service_name: str, models_dir: Optional[Path]) -> str:
    """The method, defined in the .cpp."""
    method_name = _op_to_client_method(op["name"])
    # Definitions must NOT repeat default argument values (C++ rule)
    params = _make_params(op, with_defaults=False)
    return_type = _make_return_type(op)
    params_str = ", ".join(params)

    body_model = op.get("bodyModel")
    query_model = op.get("queryModel")
    path_model = op.get("pathModel")
    multipart_model = op.get("multipartModel")
    header_names: List[str] = op.get("headerNames", [])
    auth = op.get("auth")
    consumes = op.get("consumes", "application/json")
    produces = op.get("produces", "application/json")
    response_model = op.get("responseModel")
    method = op["method"]
    path = op["path"]

    lines: List[str] = []
    lines.append(f"{return_type} {service_name}Client::{method_name}({params_str}) const noexcept\n{{")

    # ── The request models, built from their Fields ───────────────────────────
    if body_model:
        lines += (_gen_model_list(op, body_model) if op.get("bodyArray")
                  else _gen_model(op, body_model, "request"))
    if query_model:
        lines += _gen_model(op, query_model, "query")
    if path_model:
        lines += _gen_model(op, path_model, "path")
    if multipart_model:
        lines += _gen_model(op, multipart_model, "multipart")

    # ── URL ──────────────────────────────────────────────────────────────────
    # The credential goes where the endpoint's `auth:` says: the settings' key, or a token of the JWT
    # provider; none is sent while it is empty.
    credential = ("apiKey_" if auth["credential"] == "key" else "jwtToken()") if auth else ""
    url = _url_expr(path, query_model, path_model, models_dir)
    if auth and auth["place"] == "query":
        lines.append(f'    const std::string url = withCredentialParameter(baseUrl_ + {url}, "{auth["name"]}", {credential});')
    else:
        lines.append(f"    const std::string url = baseUrl_ + {url};")

    # ── Headers: the credential's, then the endpoint's ────────────────────────
    # Optional HTTP headers are added below; without them the map is never changed.
    headers_decl = ("std::map<std::string, std::string> headers" if header_names
                    else "const std::map<std::string, std::string> headers")
    if auth and auth["place"] == "header":
        lines.append(f'    {headers_decl} = credentialHeader("{auth["name"]}", {credential});')
    elif auth and auth["place"] == "bearer":
        lines.append(f'    {headers_decl} = credentialHeader("authorization", bearer({credential}));')
    else:
        lines.append(f"    {headers_decl}{{}};")

    # ── Optional HTTP headers ─────────────────────────────────────────────────
    for h in header_names:
        cpp_name = _header_to_cpp_param(h)
        lines.append(f'    if ({cpp_name}.has_value()) {{')
        lines.append(f'        headers.insert_or_assign("{h}", *{cpp_name});')
        lines.append('    }')

    # ── Serialise request body ────────────────────────────────────────────────
    if body_model:
        if consumes == "application/x-protobuf":
            mime = "application/x-protobuf"
        else:
            mime = "application/json"
        if mime == "application/json" and op.get("bodyArray"):
            lines.append("    boxpp::ensureNlohmannJsonWriterRegistered();")
            lines.append("    nlohmann::json list = nlohmann::json::array();")
            lines.append("    for (const auto& item : requestModels) {")
            lines.append(f'        const boxpp::WriteResult<nlohmann::json> writeResult = {body_model}Validator::write<nlohmann::json>(item, "{mime}");')
            lines.append("        if (!writeResult.ok() || !writeResult.data.has_value()) {")
            error_ret = _make_error_return(op, 'writeResult.error.value_or("serialization error")', _refused_status(op))
            lines.append(f"            return {error_ret};")
            lines.append("        }")
            lines.append("        list.push_back(*writeResult.data);")
            lines.append("    }")
            lines.append("    const std::string serializedBody = list.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);")
        elif mime == "application/json":
            lines.append("    boxpp::ensureNlohmannJsonWriterRegistered();")
            lines.append(f'    const boxpp::WriteResult<nlohmann::json> writeResult = {body_model}Validator::write<nlohmann::json>(requestModel, "{mime}");')
            lines.append("    if (!writeResult.ok() || !writeResult.data.has_value()) {")
            error_ret = _make_error_return(op, 'writeResult.error.value_or("serialization error")', _refused_status(op))
            lines.append(f"        return {error_ret};")
            lines.append("    }")
            lines.append("    const std::string serializedBody = writeResult.data->dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);")
        else:
            lines.append(f'    const boxpp::WriteResult<std::string> writeResult = {body_model}Validator::write<std::string>(requestModel, "{mime}");')
            lines.append("    if (!writeResult.ok() || !writeResult.data.has_value()) {")
            error_ret = _make_error_return(op, 'writeResult.error.value_or("serialization error")', _refused_status(op))
            lines.append(f"        return {error_ret};")
            lines.append("    }")

    # ── HTTP call ─────────────────────────────────────────────────────────────
    if method == "get":
        lines.append("    const boxpp::HttpClientResponse response = transport_->get(url, headers, timeoutMs_);")
    elif method in ("post", "put", "patch"):
        if body_model:
            if consumes == "application/json":
                lines.append(f'    const boxpp::HttpClientResponse response = transport_->{method}(url, serializedBody, "{consumes}", headers, timeoutMs_);')
            else:
                lines.append(f'    const boxpp::HttpClientResponse response = transport_->{method}(url, *writeResult.data, "{consumes}", headers, timeoutMs_);')
        elif multipart_model:
            # Multipart is complex; emit a placeholder that still compiles
            lines.append(f"    // NOTE: multipart/form-data serialisation is not auto-generated.")
            lines.append(f"    // Build the multipart body manually and call transport_->post() directly.")
            lines.append(f"    static_cast<void>(multipartModel);")
            lines.append(f"    const boxpp::HttpClientResponse response = transport_->{method}(url, \"\", \"multipart/form-data\", headers, timeoutMs_);")
        else:
            lines.append(f'    const boxpp::HttpClientResponse response = transport_->{method}(url, "", "application/json", headers, timeoutMs_);')
    else:
        call = "remove" if method == "delete" else method  # `delete` is a C++ keyword
        lines.append(f"    const boxpp::HttpClientResponse response = transport_->{call}(url, headers, timeoutMs_);")

    # ── Check HTTP status ─────────────────────────────────────────────────────
    # Any other status the spec knows (declared, or boxpp's own 400/401/500) is an error with its
    # Error message; one the spec doesn't know is reported as such: the server broke its contract.
    success = op.get("successStatus", 200)
    known = sorted({r["code"] for r in op.get("responses") or []} | set(op.get("derivedStatuses") or []))
    lines.append(f"    if (response.statusCode != {success}) {{")
    error_ret = _make_error_return(op, "errorOf(response, {" + ", ".join(str(c) for c in known if c != success) + "})")
    lines.append(f"        return {error_ret};")
    lines.append("    }")

    # ── Deserialise response ─────────────────────────────────────────────────
    if response_model and op.get("responseArray"):
        lines.append(f"    return parseJsonListResponse<{response_model}, {response_model}Validator>(response);")
    elif response_model and op.get("responseOptional"):
        lines.append(f"    return parseJsonOptionalResponse<{response_model}, {response_model}Validator>(response);")
    elif response_model:
        if produces == "application/x-protobuf":
            lines.append(f"    // NOTE: protobuf response — deserialise via ProtobufReader when available.")
            lines.append(f"    // For now falling back to JSON (works if server also speaks JSON).")
            lines.append(f"    return parseJsonResponse<{response_model}, {response_model}Validator>(response);")
        else:
            lines.append(f"    return parseJsonResponse<{response_model}, {response_model}Validator>(response);")
    else:
        lines.append("    return { std::nullopt, response.statusCode };")

    lines.append("}")
    return "\n".join(lines)


# ---------------------------------------------------------------------------
# At least once: <C>AtLeastOnce, <C>Sender, <C>Verdicts
# ---------------------------------------------------------------------------

def _at_least_once(op: Dict) -> bool:
    """Whether the endpoint can be called at least once: not when its spec says `idempotent: false`
    (a duplicate would do it twice), nor with a multipart body (the client doesn't write one)."""
    return op.get("idempotent", True) and not op.get("multipartModel")


def _has_verdict(op: Dict) -> bool:
    """A 207 answers item by item, so its 2xx can carry refusals: the service's getVerdictOf decides."""
    return op.get("successStatus") == 207 and bool(op.get("responseModel"))


def _send_name(op: Dict) -> str:
    """The sender's member that sends one endpoint's stored call: `send<Method>`."""
    method_name = _op_to_client_method(op["name"])
    return f"send{method_name[0].upper()}{method_name[1:]}"


def _verdict_types(operations: List[Dict]) -> List[str]:
    types: List[str] = []
    for op in operations:
        if _has_verdict(op) and _response_type(op) not in types:
            types.append(_response_type(op))
    return types


def _alo_part(model: str, fields: str, part: str) -> List[str]:
    """Writes the request model built from the parameter `<fields>` (its Fields) into the call's JSON as
    `<part>`; a refusal is the write's failure, nothing written."""
    return [
        f"    const boxpp::CreateResult<{model}> {fields}Result = {model}Validator::create({fields});",
        f"    if (!{fields}Result.ok() || !{fields}Result.model) {{",
        f'        return boxpp::badRequest("{fields}: " + {fields}Result.error.value_or("invalid"));',
        "    }",
        f'    const boxpp::WriteResult<nlohmann::json> {fields}Written = {model}Validator::write<nlohmann::json>(*{fields}Result.model, "application/json");',
        f"    if (!{fields}Written.ok() || !{fields}Written.data.has_value()) {{",
        f'        return boxpp::internal("{fields}: " + {fields}Written.error.value_or("serialization error"));',
        "    }",
        f'    call.emplace("{part}", *{fields}Written.data);',
    ]


def _alo_implementation(op: Dict, class_name: str) -> str:
    """The at-least-once method: the call's JSON (`body`, `query`, `path`, `headers`), written."""
    method_name = _op_to_client_method(op["name"])
    params_str = ", ".join(_make_params(op, with_defaults=False))
    body_model = op.get("bodyModel")
    lines = [f"std::optional<boxpp::ServiceError> {class_name}::{method_name}({params_str}) const noexcept\n{{",
             "    boxpp::ensureNlohmannJsonWriterRegistered();",
             "    nlohmann::json call = nlohmann::json::object();"]
    if body_model and op.get("bodyArray"):
        lines += [
            "    nlohmann::json list = nlohmann::json::array();",
            "    std::uint64_t index = 0;",
            "    for (const auto& item : request) {",
            f"        const boxpp::CreateResult<{body_model}> itemResult = {body_model}Validator::create(item);",
            "        if (!itemResult.ok() || !itemResult.model) {",
            '            return boxpp::badRequest("request[" + std::to_string(index) + "]: " + itemResult.error.value_or("invalid"));',
            "        }",
            f'        const boxpp::WriteResult<nlohmann::json> itemWritten = {body_model}Validator::write<nlohmann::json>(*itemResult.model, "application/json");',
            "        if (!itemWritten.ok() || !itemWritten.data.has_value()) {",
            '            return boxpp::internal("request[" + std::to_string(index) + "]: " + itemWritten.error.value_or("serialization error"));',
            "        }",
            "        list.push_back(*itemWritten.data);",
            "        ++index;",
            "    }",
            '    call.emplace("body", std::move(list));',
        ]
    elif body_model:
        lines += _alo_part(body_model, "request", "body")
    if op.get("queryModel"):
        lines += _alo_part(op["queryModel"], "query", "query")
    if op.get("pathModel"):
        lines += _alo_part(op["pathModel"], "path", "path")
    header_names: List[str] = op.get("headerNames", [])
    if header_names:
        lines.append("    nlohmann::json headers = nlohmann::json::object();")
        for h in header_names:
            cpp_name = _header_to_cpp_param(h)
            lines += [f"    if ({cpp_name}.has_value()) {{",
                      f'        headers.emplace("{h}", *{cpp_name});',
                      "    }"]
        lines.append('    call.emplace("headers", std::move(headers));')
    lines.append(f'    return write("{method_name}", call.dump(-1, \' \', false, nlohmann::json::error_handler_t::replace));')
    lines.append("}")
    return "\n".join(lines)


def _alo_header(spec: Dict, class_name: str, client_class: str, operations: List[Dict], namespace: str) -> str:
    model_includes = "\n".join(_model_include(spec, m) for m in _models_of(operations))
    declarations: List[str] = []
    for op in operations:
        method_name = _op_to_client_method(op["name"])
        params_str = ", ".join(_make_params(op, with_defaults=True))
        if _at_least_once(op):
            declarations.append(f"  // {op['method'].upper()} {op['path']}\n"
                                f"  std::optional<boxpp::ServiceError> {method_name}({params_str}) const noexcept;")
        else:
            why = "idempotent: false: a duplicate would do it twice" if not op.get("idempotent", True) \
                else "a multipart body isn't written"
            declarations.append(f"  // {op['method'].upper()} {op['path']}: not at least once ({why})\n"
                                f"  std::optional<boxpp::ServiceError> {method_name}({params_str}) const noexcept = delete;")
    return f"""\
{banner("cpp-client", Path(spec[SPEC_PATH_KEY]).name)}
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "generated/cpp/boxpp/ServiceError.hpp"
#include <boxpp/service/outbox/OutboxWriter.hpp>

{model_includes}

namespace {namespace} {{

/// {client_class}'s calls at least once (docs/proposals/OUTBOX.md): what `tx.atLeastOnce(client)`
/// returns. Each endpoint takes what the client's takes and writes the call through the writer (the
/// storage's boxpp::SqlTransaction, so it commits or rolls back with the business rows) instead of sending
/// it: the request models, built by their validators as the client builds them (a refusal is the
/// failure, nothing written), never a credential. boxpp sends it after the commit, through the client
/// ({class_name[:-len("AtLeastOnce")]}Sender), and again until it is delivered or refused. An endpoint
/// that isn't idempotent is deleted: calling it at least once doesn't compile.
class {class_name} {{
public:
    /// The calls are written through `writer`, which outlives the form, with the ordering key, if any.
    {class_name}(boxpp::OutboxWriter& writer, std::optional<std::string> orderingKey) noexcept;

{chr(10).join(declarations)}

private:
    std::optional<boxpp::ServiceError> write(std::string_view endpoint, const std::string& request) const noexcept;

    boxpp::OutboxWriter& writer_;
    const std::optional<std::string> orderingKey_;
}};

}}  // namespace {namespace}
"""


def _alo_impl(spec: Dict, class_name: str, client_class: str, operations: List[Dict], namespace: str) -> str:
    validator_includes = "\n".join(_validator_include(spec, m) for m in _models_of(operations))
    implementations = [_alo_implementation(op, class_name) for op in operations if _at_least_once(op)]
    return f"""\
{banner("cpp-client", Path(spec[SPEC_PATH_KEY]).name)}
#include "{class_name}.hpp"

#include "{client_class}.hpp"
#include "generated/cpp/boxpp/NewOutboxCallDataValidator.hpp"
#include <boxpp/adapters/json/NlohmannJsonWriter.hpp>
#include <boxpp/adapters/json/NlohmannJsonWriterRegistration.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <nlohmann/json.hpp>

{validator_includes}

#include <utility>

namespace {namespace} {{

{class_name}::{class_name}(boxpp::OutboxWriter& writer, std::optional<std::string> orderingKey) noexcept
    : writer_(writer)
    , orderingKey_(std::move(orderingKey))
{{
}}

std::optional<boxpp::ServiceError> {class_name}::write(std::string_view endpoint, const std::string& request) const noexcept
{{
    const boxpp::CreateResult<boxpp::NewOutboxCallData> call = boxpp::NewOutboxCallDataValidator::create(
        boxpp::NewOutboxCallData::Fields{{std::string({client_class}::kName), std::string(endpoint), request, orderingKey_}});
    if (!call.ok() || !call.model) {{
        return boxpp::internal("{client_class}: a call to " + std::string(endpoint) + " isn't an outbox call: " + call.error.value_or("refused"));
    }}
    return writer_.writeCall(*call.model);
}}

{(chr(10) + chr(10)).join(implementations)}

}}  // namespace {namespace}
"""


def _verdicts_header(spec: Dict, class_name: str, client_class: str, operations: List[Dict], namespace: str) -> str:
    types = _verdict_types(operations)
    models = [op["responseModel"] for op in operations if _has_verdict(op)]
    includes = "\n".join(sorted({_model_include(spec, m) for m in models}))
    declarations = "\n".join(f"    virtual boxpp::Delivery getVerdictOf(const {t}& answer) const noexcept = 0;" for t in types)
    return f"""\
{banner("cpp-client", Path(spec[SPEC_PATH_KEY]).name)}
#pragma once

#include <vector>

#include "generated/cpp/boxpp/Delivery.hpp"

{includes}

namespace {namespace} {{

/// What the service says of a 2xx that carries refusals (a 207: one answer per item), for
/// {client_class}'s at-least-once calls: delivered, retry or refused (boxpp::delivered(),
/// boxpp::retry(…), boxpp::refused(…)). The service implements it and gives it to the sender; every
/// other answer gets boxpp's default verdict (boxpp::deliveryOf).
class {class_name} {{
public:
    virtual ~{class_name}() noexcept = default;

{declarations}
}};

}}  // namespace {namespace}
"""


def _sender_header(spec: Dict, class_name: str, client_class: str, verdicts_class: Optional[str],
                   operations: List[Dict], namespace: str) -> str:
    verdict_include = f'#include "{verdicts_class}.hpp"\n' if verdicts_class else ""
    verdict_param = f", const {verdicts_class}& verdicts" if verdicts_class else ""
    verdict_doc = " and `verdicts` (the service's, for the 207s)" if verdicts_class else ""
    verdict_member = f"    const {verdicts_class}& verdicts_;\n" if verdicts_class else ""
    header_of = ("\n    /// A stored call's header, or none.\n"
                 "    static std::optional<std::string> headerOf(const nlohmann::json& request, const char* name) noexcept;\n"
                 if any(op.get("headerNames") for op in operations if _at_least_once(op)) else "")
    sends = "\n".join(f"    boxpp::Delivery {_send_name(op)}(const nlohmann::json& request) const noexcept;"
                      for op in operations if _at_least_once(op))
    return f"""\
{banner("cpp-client", Path(spec[SPEC_PATH_KEY]).name)}
#pragma once

#include <optional>
#include <string>

#include "{client_class}.hpp"
{verdict_include}#include <boxpp/service/outbox/OutboxSender.hpp>
#include <nlohmann/json_fwd.hpp>

namespace {namespace} {{

/// Sends the at-least-once calls {client_class[:-len("Client")]}AtLeastOnce wrote (docs/proposals/OUTBOX.md):
/// reads each back into its request models and calls the client's endpoint, whose settings apply (where
/// the server is, its key, its timeout). The verdict is boxpp::deliveryOf(status){" or, for a 207, the service's getVerdictOf(answer)" if verdicts_class else ""}.
/// A stored call that doesn't read back is refused. The service builds one in its constructor and gives it
/// to its boxpp::Outbox.
class {class_name} final : public boxpp::OutboxSender {{
public:
    /// Through `client`{verdict_doc}, which outlive the sender.
    {class_name}(const {client_class}& client{verdict_param}) noexcept;

    std::string client() const noexcept override;
    boxpp::Delivery send(const boxpp::OutboxCallData& call) const noexcept override;

private:
{sends}
{header_of}
    const {client_class}& client_;
{verdict_member}}};

}}  // namespace {namespace}
"""


def _read_part(op: Dict, model: str, var: str, part: str, method_name: str) -> List[str]:
    """`<var>`, the Fields of the request model stored as `<part>`; a part that doesn't read back refuses
    the call."""
    return [
        f'    const auto {var}Json = request.find("{part}");',
        f"    if ({var}Json == request.end()) {{",
        f'        return boxpp::refused("{method_name}: the stored call has no {part}");',
        "    }",
        f"    const {model}Validator::CreateResult {var}Read = {model}Validator::create<boxpp::NlohmannJsonReader>({var}Json->dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));",
        f"    if (!{var}Read.ok() || !{var}Read.model) {{",
        f'        return boxpp::refused("{method_name}: the stored {part} doesn\'t read back: " + {var}Read.error.value_or("invalid"));',
        "    }",
        f"    const {model}::Fields {var} = {var}Read.model->fields();",
    ]


def _sender_send_impl(op: Dict, class_name: str) -> str:
    method_name = _op_to_client_method(op["name"])
    send_name = _send_name(op)
    body_model = op.get("bodyModel")
    args: List[str] = []
    has_inputs = bool(body_model or op.get("queryModel") or op.get("pathModel") or op.get("headerNames"))
    parameter = "request" if has_inputs else "/*request*/"
    lines = [f"boxpp::Delivery {class_name}::{send_name}(const nlohmann::json& {parameter}) const noexcept\n{{"]
    if body_model and op.get("bodyArray"):
        lines += [
            '    const auto bodyJson = request.find("body");',
            "    if (bodyJson == request.end() || !bodyJson->is_array()) {",
            f'        return boxpp::refused("{method_name}: the stored call has no body");',
            "    }",
            f"    std::vector<{body_model}::Fields> body;",
            "    for (const nlohmann::json& item : *bodyJson) {",
            f"        const {body_model}Validator::CreateResult itemRead = {body_model}Validator::create<boxpp::NlohmannJsonReader>(item.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));",
            "        if (!itemRead.ok() || !itemRead.model) {",
            f'            return boxpp::refused("{method_name}: the stored body doesn\'t read back: " + itemRead.error.value_or("invalid"));',
            "        }",
            "        body.push_back(itemRead.model->fields());",
            "    }",
        ]
        args.append("body")
    elif body_model:
        lines += _read_part(op, body_model, "body", "body", method_name)
        args.append("body")
    if op.get("queryModel"):
        lines += _read_part(op, op["queryModel"], "query", "query", method_name)
        args.append("query")
    if op.get("pathModel"):
        lines += _read_part(op, op["pathModel"], "path", "path", method_name)
        args.append("path")
    for h in op.get("headerNames", []):
        cpp_name = _header_to_cpp_param(h)
        lines.append(f'    const std::optional<std::string> {cpp_name} = headerOf(request, "{h}");')
        args.append(cpp_name)
    lines.append(f"    const {_make_return_type(op)} answer = client_.{method_name}({', '.join(args)});")
    if _has_verdict(op):
        lines += [
            f"    if (answer.statusCode == {op['successStatus']}) {{",
            '        return answer.data ? verdicts_.getVerdictOf(*answer.data) : boxpp::retry("the answer doesn\'t read: " + answer.error.value_or("no body"));',
            "    }",
        ]
    lines.append("    return boxpp::deliveryOf(answer.statusCode, answer.error);")
    lines.append("}")
    return "\n".join(lines)


def _sender_impl(spec: Dict, class_name: str, client_class: str, verdicts_class: Optional[str],
                 operations: List[Dict], namespace: str) -> str:
    sendable = [op for op in operations if _at_least_once(op)]
    validator_includes = "\n".join(_validator_include(spec, m) for m in _models_of(sendable))
    verdict_param = f", const {verdicts_class}& verdicts" if verdicts_class else ""
    verdict_init = "\n    , verdicts_(verdicts)" if verdicts_class else ""
    dispatch = "\n".join(
        f'    if (call.endpoint() == "{_op_to_client_method(op["name"])}") {{\n'
        f'        return {_send_name(op)}(request);\n'
        "    }" for op in sendable)
    sends = "\n\n".join(_sender_send_impl(op, class_name) for op in sendable)
    uses_headers = any(op.get("headerNames") for op in sendable)
    header_of = (f"""
std::optional<std::string> {class_name}::headerOf(const nlohmann::json& request, const char* name) noexcept
{{
    const auto headers = request.find("headers");
    if (headers == request.end() || !headers->is_object()) {{
        return std::nullopt;
    }}
    const auto header = headers->find(name);
    if (header == headers->end() || !header->is_string()) {{
        return std::nullopt;
    }}
    return header->get<std::string>();
}}
""" if uses_headers else "")
    return f"""\
{banner("cpp-client", Path(spec[SPEC_PATH_KEY]).name)}
#include "{class_name}.hpp"

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/service/outbox/Deliveries.hpp>
#include <nlohmann/json.hpp>

{validator_includes}

#include <optional>
#include <string>
#include <vector>

namespace {namespace} {{
{header_of}
{class_name}::{class_name}(const {client_class}& client{verdict_param}) noexcept
    : client_(client){verdict_init}
{{
}}

std::string {class_name}::client() const noexcept
{{
    return std::string({client_class}::kName);
}}

boxpp::Delivery {class_name}::send(const boxpp::OutboxCallData& call) const noexcept
{{
    const nlohmann::json request = nlohmann::json::parse(call.request(), nullptr, /*allow_exceptions=*/false);
    if (!request.is_object()) {{
        return boxpp::refused("the stored call isn't a JSON object");
    }}
{dispatch}
    return boxpp::refused("{client_class} has no endpoint " + call.endpoint() + " to call at least once");
}}

{sends}

}}  // namespace {namespace}
"""


# ---------------------------------------------------------------------------
# Main generator
# ---------------------------------------------------------------------------

def _servers(operations: List[Dict]) -> List[str]:
    servers: List[str] = []
    for op in operations:
        if op["server"] not in servers:
            servers.append(op["server"])
    return servers


def generate(spec: Dict, service_name: str, models_dir: Optional[Path],
             namespace: str = "boxpp") -> Dict[str, str]:
    """Every file of the client, by file name: <Service><Server>Client.hpp and .cpp, one class per
    HTTP server."""
    operations = http_operations(spec)
    if not operations:
        raise ValueError(f"No HTTP operations found in service spec '{service_name}'")
    for op in operations:
        op["resultTemplate"] = _result_template(spec)
        op["voidResult"] = _void_result(spec)
        op["refusedStatus"] = "0" if third_party(spec) else "400"
    files: Dict[str, str] = {}
    for server in _servers(operations):
        ops = [op for op in operations if op["server"] == server]
        class_name = f"{service_name}{pascal(server)}Client"
        stem = class_name[:-len("Client")]
        files[f"{class_name}.hpp"] = _client_header(spec, class_name, server, ops, models_dir, namespace)
        files[f"{class_name}.cpp"] = _client_impl(spec, class_name, ops, models_dir, namespace)
        files[f"{stem}AtLeastOnce.hpp"] = _alo_header(spec, f"{stem}AtLeastOnce", class_name, ops, namespace)
        files[f"{stem}AtLeastOnce.cpp"] = _alo_impl(spec, f"{stem}AtLeastOnce", class_name, ops, namespace)
        verdicts = f"{stem}Verdicts" if _verdict_types(ops) else None
        if verdicts:
            files[f"{verdicts}.hpp"] = _verdicts_header(spec, verdicts, class_name, ops, namespace)
        files[f"{stem}Sender.hpp"] = _sender_header(spec, f"{stem}Sender", class_name, verdicts, ops, namespace)
        files[f"{stem}Sender.cpp"] = _sender_impl(spec, f"{stem}Sender", class_name, verdicts, ops, namespace)
    return files


def file_names(spec: Dict) -> List[str]:
    """The files generate() writes (for CMake)."""
    operations = http_operations(spec)
    names: List[str] = []
    for server in _servers(operations):
        stem = f"{spec['name']}{pascal(server)}"
        names += [f"{stem}Client.hpp", f"{stem}Client.cpp", f"{stem}AtLeastOnce.hpp", f"{stem}AtLeastOnce.cpp"]
        if _verdict_types([op for op in operations if op["server"] == server]):
            names.append(f"{stem}Verdicts.hpp")
        names += [f"{stem}Sender.hpp", f"{stem}Sender.cpp"]
    return names


def _models_of(operations: List[Dict]) -> List[str]:
    models: List[str] = []
    for op in operations:
        for key in ("responseModel", "bodyModel", "queryModel", "pathModel", "multipartModel"):
            model = op.get(key)
            if model and model not in models:
                models.append(model)
    return models


def _uses_jwt(operations: List[Dict]) -> bool:
    """Whether an endpoint of the server has `auth: jwt(…)`: its client then takes a JWT provider."""
    return any((op.get("auth") or {}).get("credential") == "jwt" for op in operations)


def _client_header(spec: Dict, class_name: str, server: str, operations: List[Dict],
                   models_dir: Optional[Path], namespace: str) -> str:
    """<Service><Server>Client.hpp: the client of one HTTP server, declared."""
    model_includes = "\n".join(_model_include(spec, m) for m in _models_of(operations))
    declarations = "\n\n".join(_gen_declaration(op) for op in operations)
    jwt = _uses_jwt(operations)
    jwt_usage = " of its JWT provider" if jwt else ""
    jwt_example = ", [] { return myTokens.current(); }" if jwt else ""
    jwt_alias = ("    /// Returns a fresh JWT on each call, for the endpoints with `auth: jwt(…)`. It must not throw: the\n"
                 "    /// client's methods are noexcept.\n"
                 "    using JwtProvider = std::function<std::string()>;\n\n") if jwt else ""
    jwt_param = "\n    /// @param jwtProvider  Called before each request to an endpoint with `auth: jwt(…)`." if jwt else ""
    jwt_arg = ", JwtProvider jwtProvider" if jwt else ""
    jwt_token_decl = ("    /// A token of the JWT provider, or \"\" without one.\n"
                      "    std::string jwtToken() const noexcept;\n") if jwt else ""
    jwt_member = "    const JwtProvider jwtProvider_;\n" if jwt else ""
    result = _result_template(spec)
    result_includes = ("#include <boxpp/client/ClientResult.hpp>\n#include <boxpp/client/ClientVoidResult.hpp>"
                       if third_party(spec) else
                       "#include <boxpp/client/ServiceClientResult.hpp>\n#include <boxpp/client/ServiceClientVoidResult.hpp>")
    return f"""\
{banner("cpp-client", Path(spec[SPEC_PATH_KEY]).name)}
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// HTTP transport interface and client result types
{result_includes}
#include <boxpp/client/HttpClientResponse.hpp>
#include <boxpp/client/HttpTransport.hpp>
#include <settings/ClientSettings.hpp>

{model_includes}

namespace {namespace} {{

class {class_name[:-len("Client")]}AtLeastOnce;

/// A type-safe client of the '{server}' HTTP server (resources.http) of {spec['name']}: one method per
/// endpoint, which writes the request models with the validators the server uses and reads the
/// response the same way. It is built from its settings (where the server is, the key, the timeout)
/// over an HttpTransport (the service's clientTransport(), a CurlTransport, or a mock), and puts the
/// key, or a token{jwt_usage}, where each endpoint's `auth:` says. Its methods are const and only read
/// what the constructor set, so one client serves every thread (the transport is thread-safe).
///
/// Usage:
///   const {class_name} client(transport, settings{jwt_example});
///   const {result}<…> result = client.someEndpoint(…);
///   if (result.ok()) {{ /* use *result.data */ }}
///
/// At least once: `tx.atLeastOnce(client).someEndpoint(…)` writes the call in the storage transaction
/// instead (<Service><Server>AtLeastOnce), and the <Service><Server>Sender the service gives its
/// boxpp::Outbox sends it through this client after the commit.
class {class_name} {{
public:
    /// Its calls at least once: what `tx.atLeastOnce(client)` returns (docs/proposals/OUTBOX.md).
    using AtLeastOnce = {class_name[:-len("Client")]}AtLeastOnce;
{jwt_alias}    /// @param transport  HTTP transport implementation (required).
    /// @param settings   base_url (no trailing slash), api_key (sent where an endpoint's `auth: key(…)` says;
    ///                   nothing is sent without one) and timeout.{jwt_param}
    {class_name}(std::shared_ptr<boxpp::HttpTransport> transport, const ClientSettings& settings{jwt_arg}) noexcept;

    // ── Endpoints ─────────────────────────────────────────────────────────────
{declarations}

    /// How an at-least-once call names this client in boxpp_outbox.
    static constexpr std::string_view kName = "{spec['name']}/{server}";

private:
    // ── Where a credential goes ───────────────────────────────────────────────
    /// {{name: credential}}, or nothing for an empty credential.
    static std::map<std::string, std::string> credentialHeader(std::string_view name, const std::string& credential) noexcept;
    /// "Bearer <credential>" (RFC 6750), or "" for an empty credential.
    static std::string bearer(const std::string& credential) noexcept;
    /// `url` with the query parameter name=credential appended, or unchanged for an empty credential.
    static std::string withCredentialParameter(const std::string& url, std::string_view name, const std::string& credential) noexcept;
{jwt_token_decl}
    // ── URL builders ──────────────────────────────────────────────────────────
    // Serialises a request model to JSON via its validator, then converts the
    // JSON key-value pairs into a URL query string (?k1=v1&k2=v2), leaving out
    // the fields the path already carries.
    template<typename QueryModel, typename QueryValidator>
    static std::string buildQueryString(const QueryModel& params, const std::set<std::string>& inPath = {{}}) noexcept;

    /// Percent-encodes everything but RFC 3986 unreserved characters.
    static std::string urlEncode(std::string_view text) noexcept;

    // ── Response parser ───────────────────────────────────────────────────────
    template<typename Model, typename Validator>
    static {result}<Model> parseJsonResponse(const boxpp::HttpClientResponse& response) noexcept;
    template<typename Model, typename Validator>
    static {result}<std::vector<Model>> parseJsonListResponse(const boxpp::HttpClientResponse& response) noexcept;
    // A `json::optional<Model>` answer: the model, or an empty optional for `null`.
    template<typename Model, typename Validator>
    static {result}<std::optional<Model>> parseJsonOptionalResponse(const boxpp::HttpClientResponse& response) noexcept;
    // "HTTP <status>: <the Error body's message>"; a status the spec doesn't declare says so.
    static std::string errorOf(const boxpp::HttpClientResponse& response, std::initializer_list<std::int32_t> declared) noexcept;

    const std::shared_ptr<boxpp::HttpTransport> transport_;
    const std::string baseUrl_;
    const std::string apiKey_;
    const std::chrono::milliseconds timeoutMs_;
{jwt_member}}};

}}  // namespace {namespace}
"""


def _client_impl(spec: Dict, class_name: str, operations: List[Dict], models_dir: Optional[Path],
                 namespace: str) -> str:
    """<Service><Server>Client.cpp: its members. The private templates (the query string, the
    response parsers) are defined first: only this file uses them."""
    validator_includes = "\n".join(_validator_include(spec, m) for m in _models_of(operations))
    implementations = "\n\n".join(_gen_implementation(op, class_name[:-len("Client")], models_dir)
                                  for op in operations)
    jwt = _uses_jwt(operations)
    jwt_arg = ", JwtProvider jwtProvider" if jwt else ""
    jwt_init = "\n    , jwtProvider_(std::move(jwtProvider))" if jwt else ""
    jwt_token_def = (f"\nstd::string {class_name}::jwtToken() const noexcept\n{{\n"
                     "    return jwtProvider_ ? jwtProvider_() : std::string();\n}\n") if jwt else ""
    result = _result_template(spec)
    return f"""\
{banner("cpp-client", Path(spec[SPEC_PATH_KEY]).name)}
#include "{class_name}.hpp"

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/adapters/json/NlohmannJsonWriter.hpp>
#include <boxpp/adapters/json/NlohmannJsonWriterRegistration.hpp>
#include <nlohmann/json.hpp>
#include <boxpp/model/ModelValidator.hpp>

{validator_includes}

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <sstream>
#include <utility>

namespace {namespace} {{

{class_name}::{class_name}(std::shared_ptr<boxpp::HttpTransport> transport, const ClientSettings& settings{jwt_arg}) noexcept
    : transport_(std::move(transport))
    , baseUrl_(settings.baseUrl())
    , apiKey_(settings.apiKey().value_or(""))
    , timeoutMs_(settings.timeout()){jwt_init}
{{
}}

// ── Where a credential goes ───────────────────────────────────────────────────

std::map<std::string, std::string> {class_name}::credentialHeader(std::string_view name, const std::string& credential) noexcept
{{
    if (credential.empty()) {{
        return {{}};
    }}
    return {{ {{ std::string(name), credential }} }};
}}

std::string {class_name}::bearer(const std::string& credential) noexcept
{{
    return credential.empty() ? std::string() : "Bearer " + credential;
}}

std::string {class_name}::withCredentialParameter(const std::string& url, std::string_view name, const std::string& credential) noexcept
{{
    if (credential.empty()) {{
        return url;
    }}
    return url + (url.find('?') == std::string::npos ? "?" : "&") + urlEncode(name) + "=" + urlEncode(credential);
}}
{jwt_token_def}
// ── URL builders ──────────────────────────────────────────────────────────────

std::string {class_name}::urlEncode(std::string_view text) noexcept
{{
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setfill('0');
    for (const char character : text) {{
        const std::uint8_t byte = static_cast<std::uint8_t>(character);
        if (std::isalnum(byte) || character == '-' || character == '_' || character == '.' || character == '~') {{
            out << character;
        }} else {{
            out << '%' << std::setw(2) << static_cast<std::uint32_t>(byte);
        }}
    }}
    return out.str();
}}

template<typename QueryModel, typename QueryValidator>
std::string {class_name}::buildQueryString(const QueryModel& params, const std::set<std::string>& inPath) noexcept
{{
    // Serialise to JSON via the same validator used on the server side, then
    // convert the JSON object to a URL query string.
    const boxpp::WriteResult<nlohmann::json> written = QueryValidator::template write<nlohmann::json>(params, "application/json");
    if (!written.ok() || !written.data.has_value()) {{
        return "";
    }}
    const nlohmann::json& fields = *written.data;
    if (fields.empty() || !fields.is_object()) {{
        return "";
    }}

    std::ostringstream query;
    bool first = true;
    for (const auto& [key, value] : fields.items()) {{
        if (value.is_null() || inPath.count(key) != 0) {{
            continue;
        }}
        query << (first ? "?" : "&") << urlEncode(key) << "=";
        first = false;
        query << urlEncode(value.is_string() ? value.template get<std::string>() : value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    }}
    return query.str();
}}

// ── Response parsers ──────────────────────────────────────────────────────────

template<typename Model, typename Validator>
{result}<Model> {class_name}::parseJsonResponse(const boxpp::HttpClientResponse& response) noexcept
{{
    const typename Validator::CreateResult result = Validator::template create<boxpp::NlohmannJsonReader>(response.body);
    if (!result.ok()) {{
        return {{ nullptr, result.error.value_or("response parse error"), response.statusCode }};
    }}
    return {{ result.model, std::nullopt, response.statusCode }};
}}

template<typename Model, typename Validator>
{result}<std::optional<Model>> {class_name}::parseJsonOptionalResponse(const boxpp::HttpClientResponse& response) noexcept
{{
    const nlohmann::json body = nlohmann::json::parse(response.body, nullptr, /*allow_exceptions=*/false);
    if (body.is_discarded()) {{
        return {{ nullptr, "response parse error: not JSON", response.statusCode }};
    }}
    if (body.is_null()) {{
        return {{ std::make_shared<std::optional<Model>>(std::nullopt), std::nullopt, response.statusCode }};
    }}
    const typename Validator::CreateResult result = Validator::template create<boxpp::NlohmannJsonReader>(response.body);
    if (!result.ok() || !result.model) {{
        return {{ nullptr, result.error.value_or("response parse error"), response.statusCode }};
    }}
    return {{ std::make_shared<std::optional<Model>>(*result.model), std::nullopt, response.statusCode }};
}}

template<typename Model, typename Validator>
{result}<std::vector<Model>> {class_name}::parseJsonListResponse(const boxpp::HttpClientResponse& response) noexcept
{{
    const nlohmann::json list = nlohmann::json::parse(response.body, nullptr, /*allow_exceptions=*/false);
    if (list.is_discarded()) {{
        return {{ nullptr, "response parse error: not JSON", response.statusCode }};
    }}
    if (!list.is_array()) {{
        return {{ nullptr, "response parse error: not a JSON list", response.statusCode }};
    }}
    const std::shared_ptr<std::vector<Model>> models = std::make_shared<std::vector<Model>>();
    models->reserve(list.size());
    std::uint64_t index = 0;
    for (const nlohmann::json& element : list) {{
        const typename Validator::CreateResult result = Validator::template create<boxpp::NlohmannJsonReader>(element.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
        if (!result.ok() || !result.model) {{
            return {{ nullptr, "[" + std::to_string(index) + "] " + result.error.value_or("response parse error"), response.statusCode }};
        }}
        models->push_back(*result.model);
        ++index;
    }}
    return {{ models, std::nullopt, response.statusCode }};
}}

std::string {class_name}::errorOf(const boxpp::HttpClientResponse& response, std::initializer_list<std::int32_t> declared) noexcept
{{
    const std::string status = "HTTP " + std::to_string(response.statusCode);
    if (std::find(declared.begin(), declared.end(), response.statusCode) == declared.end()) {{
        return status + ", which the spec doesn't declare";
    }}
    const nlohmann::json body = nlohmann::json::parse(response.body, nullptr, /*allow_exceptions=*/false);
    if (!body.is_object()) {{
        return status;
    }}
    const auto error = body.find("error");
    if (error == body.end() || !error->is_string()) {{
        return status;
    }}
    return status + ": " + error->get<std::string>();
}}

// ── Endpoints ─────────────────────────────────────────────────────────────────

{implementations}

}}  // namespace {namespace}
"""


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------


def run(spec_path: Path, out_dir: Path, models_dir: Optional[Path] = None, namespace: str = "boxpp",
        list_only: bool = False) -> None:
    """The service's C++ client into out_dir; list_only prints the files instead of writing them."""
    global _type_registry, _namespace
    spec_path = Path(spec_path)
    spec = load_service_spec(spec_path)
    if list_only:
        for name in file_names(spec):
            print(Path(out_dir) / name)
        return
    _type_registry = load_registry_or_exit(str(spec_path))
    _namespace = namespace
    for name, content in generate(spec, spec["name"], Path(models_dir) if models_dir else None, namespace).items():
        write_file(Path(out_dir) / name, content)
        print(f"Generated: {Path(out_dir) / name}")
