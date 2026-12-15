"""The C++ HTTP client of a service: one class per HTTP server, `<Service><Server>Client.hpp`
(declared) and `.cpp` (defined).

    boxpp cpp-client <spec.yaml> -o <dir> [--models <models dir>] [--namespace <ns>] [--list]

Each endpoint is a typed method: it takes the request models' Fields, builds the models
with their validators (a value they refuse is the call's error, status 0, nothing sent),
writes them the way the server reads them, reads the response the same way, and returns
ClientResult<Response> (or ClientVoidResult). Callers inject an HttpTransport
(CurlTransport, or a mock).
"""


import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

from boxpp_codegen.common.output import banner, write_file
from boxpp_codegen.common.naming import pascal
from boxpp_codegen.spec.service import SPEC_PATH_KEY, http_operations, load_service_spec, model_info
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
        return _field_to_url_text(f"{param_name}.{var_name}()", field_map.get(var_name, "string"))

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
    return f"std::vector<{rm}>" if op.get("responseArray") else rm


def _make_return_type(op: Dict) -> str:
    rt = _response_type(op)
    return f"boxpp::ClientResult<{rt}>" if rt else "boxpp::ClientVoidResult"


def _make_error_return(op: Dict, message: str, status: str = "response.statusCode") -> str:
    if op.get("responseModel"):
        return f"{{ nullptr, {message}, {status} }}"
    return f"{{ {message}, {status} }}"


def _gen_model(op: Dict, model: str, fields: str) -> List[str]:
    """`<fields>Model`, the model built from the parameter `<fields>` (its Fields) by its validator.
    A value the validator refuses returns the call's error, named after the parameter, with status
    0: nothing was sent."""
    error_ret = _make_error_return(op, f'"{fields}: " + {fields}Result.error.value_or("invalid")', "0")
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
        op, '"request[" + std::to_string(index) + "]: " + itemResult.error.value_or("invalid")', "0")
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
    return f"{comment}\n  {return_type} {method_name}({params_str}) noexcept;"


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
    lines.append(f"{return_type} {service_name}Client::{method_name}({params_str}) noexcept\n{{")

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
            error_ret = _make_error_return(op, 'writeResult.error.value_or("serialization error")', "0")
            lines.append(f"            return {error_ret};")
            lines.append("        }")
            lines.append("        list.push_back(*writeResult.data);")
            lines.append("    }")
            lines.append("    const std::string serializedBody = list.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);")
        elif mime == "application/json":
            lines.append("    boxpp::ensureNlohmannJsonWriterRegistered();")
            lines.append(f'    const boxpp::WriteResult<nlohmann::json> writeResult = {body_model}Validator::write<nlohmann::json>(requestModel, "{mime}");')
            lines.append("    if (!writeResult.ok() || !writeResult.data.has_value()) {")
            error_ret = _make_error_return(op, 'writeResult.error.value_or("serialization error")', "0")
            lines.append(f"        return {error_ret};")
            lines.append("    }")
            lines.append("    const std::string serializedBody = writeResult.data->dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);")
        else:
            lines.append(f'    const boxpp::WriteResult<std::string> writeResult = {body_model}Validator::write<std::string>(requestModel, "{mime}");')
            lines.append("    if (!writeResult.ok() || !writeResult.data.has_value()) {")
            error_ret = _make_error_return(op, 'writeResult.error.value_or("serialization error")', "0")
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
    files: Dict[str, str] = {}
    for server in _servers(operations):
        ops = [op for op in operations if op["server"] == server]
        class_name = f"{service_name}{pascal(server)}Client"
        files[f"{class_name}.hpp"] = _client_header(spec, class_name, server, ops, models_dir, namespace)
        files[f"{class_name}.cpp"] = _client_impl(spec, class_name, ops, models_dir, namespace)
    return files


def file_names(spec: Dict) -> List[str]:
    """The files generate() writes (for CMake)."""
    names: List[str] = []
    for server in _servers(http_operations(spec)):
        class_name = f"{spec['name']}{pascal(server)}Client"
        names += [f"{class_name}.hpp", f"{class_name}.cpp"]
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
    jwt = True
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
#include <boxpp/client/ClientResult.hpp>
#include <boxpp/client/ClientVoidResult.hpp>
#include <boxpp/client/HttpClientResponse.hpp>
#include <boxpp/client/HttpTransport.hpp>

{model_includes}

namespace {namespace} {{

/// A type-safe client of the '{server}' HTTP server (resources.http) of {spec['name']}: one method per
/// endpoint, which writes the request models with the validators the server uses and reads the
/// response the same way. It is built over an HttpTransport (the service's clientTransport(), a
/// CurlTransport, or a mock), and puts the key, or a token of its JWT provider, where each endpoint's
/// `auth:` says.
///
/// Usage:
///   const {class_name} client(transport, {{}}, "the-key", "https://host:8080");
///   const boxpp::ClientResult<…> result = client.someEndpoint(…);
///   if (result.ok()) {{ /* use *result.data */ }}
class {class_name} {{
public:
{jwt_alias}    /// @param transport    HTTP transport implementation (required).
    /// @param jwtProvider  Called before each request to an endpoint with `auth: jwt(…)`.
    /// @param apiKey       Sent where an endpoint's `auth: key(…)` says; nothing is sent without one.
    /// @param baseUrl      Optional base URL prefix (e.g. "https://host:8080").
    /// @param timeoutMs    Default request timeout (0 = no timeout).
    explicit {class_name}(
        std::shared_ptr<boxpp::HttpTransport> transport,
        JwtProvider jwtProvider = {{}},
        std::string apiKey      = {{}},
        std::string baseUrl     = {{}},
        std::chrono::milliseconds timeoutMs = std::chrono::milliseconds{{10000}}) noexcept;

    // ── Endpoints ─────────────────────────────────────────────────────────────
{declarations}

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
    static boxpp::ClientResult<Model> parseJsonResponse(const boxpp::HttpClientResponse& response) noexcept;
    template<typename Model, typename Validator>
    static boxpp::ClientResult<std::vector<Model>> parseJsonListResponse(const boxpp::HttpClientResponse& response) noexcept;
    // "HTTP <status>: <the Error body's message>"; a status the spec doesn't declare says so.
    static std::string errorOf(const boxpp::HttpClientResponse& response, std::initializer_list<std::int32_t> declared) noexcept;

    std::shared_ptr<boxpp::HttpTransport> transport_;
    JwtProvider jwtProvider_;
    std::string apiKey_;
    std::string baseUrl_;
    std::chrono::milliseconds timeoutMs_;
}};

}}  // namespace {namespace}
"""


def _client_impl(spec: Dict, class_name: str, operations: List[Dict], models_dir: Optional[Path],
                 namespace: str) -> str:
    """<Service><Server>Client.cpp: its members. The private templates (the query string, the
    response parsers) are defined first: only this file uses them."""
    validator_includes = "\n".join(_validator_include(spec, m) for m in _models_of(operations))
    implementations = "\n\n".join(_gen_implementation(op, class_name[:-len("Client")], models_dir)
                                  for op in operations)
    jwt = True
    jwt_arg = ", JwtProvider jwtProvider" if jwt else ""
    jwt_init = "\n    , jwtProvider_(std::move(jwtProvider))" if jwt else ""
    jwt_token_def = (f"\nstd::string {class_name}::jwtToken() const noexcept\n{{\n"
                     "    return jwtProvider_ ? jwtProvider_() : std::string();\n}\n") if jwt else ""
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

{class_name}::{class_name}(
    std::shared_ptr<boxpp::HttpTransport> transport,
    JwtProvider jwtProvider,
    std::string apiKey,
    std::string baseUrl,
    std::chrono::milliseconds timeoutMs) noexcept
    : transport_(std::move(transport))
    , jwtProvider_(std::move(jwtProvider))
    , apiKey_(std::move(apiKey))
    , baseUrl_(std::move(baseUrl))
    , timeoutMs_(timeoutMs)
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
boxpp::ClientResult<Model> {class_name}::parseJsonResponse(const boxpp::HttpClientResponse& response) noexcept
{{
    const typename Validator::CreateResult result = Validator::template create<boxpp::NlohmannJsonReader>(response.body);
    if (!result.ok()) {{
        return {{ nullptr, result.error.value_or("response parse error"), response.statusCode }};
    }}
    return {{ result.model, std::nullopt, response.statusCode }};
}}

template<typename Model, typename Validator>
boxpp::ClientResult<std::vector<Model>> {class_name}::parseJsonListResponse(const boxpp::HttpClientResponse& response) noexcept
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
