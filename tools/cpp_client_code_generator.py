#!/usr/bin/env python3
"""cpp_client_code_generator.py — generates a header-only C++ client class from a
service YAML specification.

Usage:
    python3 cpp_client_code_generator.py <service_spec.yaml> <output_dir> [<models_spec_dir>]

Generates:
    <output_dir>/<ServiceName>Client.hpp

The generated client exposes one typed method per HTTP endpoint so callers
never need to form HTTP requests manually.  Each method:
  - Accepts typed request model parameters (body, query, path, headers)
  - Serialises the request using the same boxpp validators as the server
  - Deserialises the response with the same validators
  - Returns ClientResult<ResponseModel> (or ClientVoidResult for void responses)

Callers inject an IHttpTransport implementation (e.g. a libcurl wrapper or a
mock) at construction time.
"""

__version__ = "1.0"

import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

try:
    import yaml
except ImportError:
    print("ERROR: PyYAML is required.  Install with: pip install pyyaml")
    sys.exit(1)


# ---------------------------------------------------------------------------
# YAML helpers
# ---------------------------------------------------------------------------

def _load_yaml(path: Path) -> Dict:
    with path.open(encoding="utf-8") as f:
        return yaml.safe_load(f)


# ---------------------------------------------------------------------------
# Operation parsing  (mirrors service_code_generator._collect_operations)
# ---------------------------------------------------------------------------

def _collect_operations(spec: Dict) -> List[Dict]:
    """Return a list of operation dicts parsed from the service spec."""
    HTTP_METHODS = {"get", "post", "put", "delete", "patch"}
    operations: List[Dict] = []

    for key, op in spec.items():
        if not isinstance(op, dict):
            continue
        # HTTP endpoints are declared as "http/<server>/<method>/<path>".
        parts = str(key).split("/", 3)
        if len(parts) < 3 or parts[0].lower() != "http" or parts[2].lower() not in HTTP_METHODS:
            continue

        server = parts[1]
        method = parts[2].lower()
        path = "/" + (parts[3] if len(parts) == 4 else "")
        op_id: Optional[str] = op.get("operationId")
        if not op_id:
            continue

        parameters = op.get("parameters", []) or []
        has_headers = False
        header_names: List[str] = []
        query_model: Optional[str] = None
        path_model: Optional[str] = None
        multipart_model: Optional[str] = None
        body_model: Optional[str] = None
        body_consumes: Optional[str] = None

        for p in parameters:
            if not isinstance(p, dict):
                continue
            for k, v in p.items():
                kl = k.lower()
                if kl == "header":
                    has_headers = True
                    header_names.append(str(v))
                elif kl == "query":
                    query_model = str(v)
                elif kl == "path":
                    path_model = str(v)
                elif kl == "multipart/form-data":
                    multipart_model = str(v)
                elif kl.startswith("application/"):
                    body_model = str(v)
                    body_consumes = k

        # Swagger-style schema.$ref body
        if not body_model:
            for p in parameters:
                if isinstance(p, dict):
                    schema = p.get("schema", {})
                    if isinstance(schema, dict):
                        ref = schema.get("$ref", "")
                        if isinstance(ref, str) and ref.startswith("#/definitions/"):
                            body_model = ref.rsplit("/", 1)[-1]

        # Determine operation kind (same logic as service_code_generator)
        if has_headers and path_model:
            kind = "headers_with_path"
        elif path_model:
            kind = "path_only"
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
        elif has_headers and query_model:
            kind = "headers_with_query"
        elif query_model:
            kind = "query_only"
        elif has_headers:
            kind = "headers_only"
        else:
            kind = "simple"

        operation: Dict = {
            "name": op_id,
            "kind": kind,
            "method": method,
            "path": path,
            "headerNames": header_names,
        }
        if body_model:
            operation["bodyModel"] = body_model
        if query_model:
            operation["queryModel"] = query_model
        if path_model:
            operation["pathModel"] = path_model
        if multipart_model:
            operation["multipartModel"] = multipart_model

        auth_spec = op.get("authorization")
        if isinstance(auth_spec, dict):
            auth_type = auth_spec.get("type")
            if auth_type:
                operation["authType"] = str(auth_type)

        # Response model
        responses = op.get("responses", {})
        if isinstance(responses, dict):
            success = responses.get("200", {})
            if isinstance(success, dict):
                for k, v in success.items():
                    if k.startswith("application/") and isinstance(v, str):
                        operation["responseModel"] = v
                        operation["produces"] = k
                        break
                else:
                    rt = success.get("type")
                    if not rt:
                        schema = success.get("schema", {})
                        if isinstance(schema, dict):
                            rt = schema.get("$ref")
                    if rt:
                        operation["responseModel"] = str(rt)

        if "produces" not in operation:
            pl = op.get("produces")
            if isinstance(pl, list) and pl:
                operation["produces"] = pl[0]

        cl = op.get("consumes")
        if isinstance(cl, list) and cl:
            operation["consumes"] = cl[0]
        elif body_consumes:
            operation["consumes"] = body_consumes

        operation["server"] = server
        operations.append(operation)

    return operations


# ---------------------------------------------------------------------------
# Model field loading
# ---------------------------------------------------------------------------

def _load_model_fields(model_name: str, models_dir: Optional[Path]) -> List[Dict]:
    """Load properties from a model YAML file.  Returns [] if not found."""
    if not models_dir:
        return []
    for subdir in [models_dir, models_dir / "requests"]:
        yaml_file = subdir / f"{model_name}.yaml"
        if yaml_file.exists():
            spec = _load_yaml(yaml_file)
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


def _is_request_model(name: str, models_dir: Optional[Path] = None) -> bool:
    """Return True when the model file lives in the requests/ sub-directory.

    When *models_dir* is provided we verify on disk (most accurate).
    Otherwise we fall back to a naming heuristic:
      • name contains "Request"  → request body / param model
      • name ends   with "Path"  → URL path-parameter model
      • name ends   with "Group" → composite input model (e.g. PoolGroup)
    """
    if models_dir is not None:
        return (models_dir / "requests" / f"{name}.yaml").exists()
    return "Request" in name or name.endswith("Path") or name.endswith("Group")


def _model_include(name: str, models_dir: Optional[Path] = None) -> str:
    if _is_request_model(name, models_dir):
        return f'#include "generated/cpp/models/requests/{name}.hpp"'
    return f'#include "generated/cpp/models/{name}.hpp"'


def _validator_include(name: str, models_dir: Optional[Path] = None) -> str:
    if _is_request_model(name, models_dir):
        return f'#include "generated/cpp/models/requests/{name}Validator.hpp"'
    return f'#include "generated/cpp/models/{name}Validator.hpp"'


# ---------------------------------------------------------------------------
# URL building code generation
# ---------------------------------------------------------------------------

def _url_expr(path: str,
              query_model: Optional[str],
              path_model: Optional[str],
              models_dir: Optional[Path]) -> str:
    """Return a C++ expression that evaluates to the request URL string.

    Handles:
    - Static paths:        "/admin/buy-in-config"
    - Path variables:      "/balance/" + std::to_string(queryParams.playerId())
    - Pure query strings:  "/path" + buildQueryString<M, V>(queryParams)
    - Mixed (path var + query tail): rarely needed here but handled
    """
    path_vars = _extract_path_vars(path)
    model_name = query_model or path_model
    param_name = "queryParams" if query_model else "pathParams"

    # Load field metadata so we can choose the right conversion
    field_map: Dict[str, str] = {}
    if model_name and models_dir:
        for f in _load_model_fields(model_name, models_dir):
            field_map[f["name"]] = f["type"]

    def _to_str(var_name: str) -> str:
        """Return C++ expression to convert a model field to std::string."""
        ftype = field_map.get(var_name, "string")
        if ftype in ("string",) or ftype.startswith("optional<string"):
            return f"{param_name}.{var_name}()"
        # numeric → std::to_string
        return f"std::to_string({param_name}.{var_name}())"

    if not path_vars:
        # No path substitution needed
        if query_model:
            # All fields go to query string
            return (f'std::string("{path}") + '
                    f'buildQueryString<{query_model}, {query_model}Validator>(queryParams)')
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

    # Any remaining query fields that were NOT path-substituted?
    remaining = [name for name in field_map if name not in substituted_vars]
    if remaining and query_model:
        # Append them as a query string
        # NOTE: buildQueryString serialises the whole model to JSON and then
        # strips fields that were already used as path vars — for simplicity
        # in this concept we append all fields; the path-var ones won't appear
        # in the query string because they were consumed by the URL path.
        url_expr = f'({url_expr}) + buildQueryString<{query_model}, {query_model}Validator>(queryParams)'

    return url_expr


# ---------------------------------------------------------------------------
# Per-operation C++ generation
# ---------------------------------------------------------------------------

def _make_params(op: Dict, with_defaults: bool = True) -> List[str]:
    """Build the ordered C++ parameter list for a client method.

    Parameters:
        with_defaults: if True (declaration), include ``= std::nullopt`` defaults
                       for optional HTTP header arguments.  If False (definition),
                       omit defaults — C++ forbids repeating them in out-of-class
                       inline definitions.
    """
    params: List[str] = []
    body_model = op.get("bodyModel")
    query_model = op.get("queryModel")
    path_model = op.get("pathModel")
    multipart_model = op.get("multipartModel")
    header_names: List[str] = op.get("headerNames", [])

    if body_model:
        params.append(f"const {body_model}& req")
    if query_model:
        params.append(f"const {query_model}& queryParams")
    if path_model:
        params.append(f"const {path_model}& pathParams")
    if multipart_model:
        params.append(f"const {multipart_model}& multipartData")
    for h in header_names:
        default = " = std::nullopt" if with_defaults else ""
        params.append(f"std::optional<std::string> {_header_to_cpp_param(h)}{default}")

    return params


def _make_return_type(op: Dict) -> str:
    rm = op.get("responseModel")
    return f"boxpp::ClientResult<{rm}>" if rm else "boxpp::ClientVoidResult"


def _make_error_return(op: Dict, message: str, status: str = "resp.statusCode") -> str:
    if op.get("responseModel"):
        return f"{{ nullptr, {message}, {status} }}"
    return f"{{ {message}, {status} }}"


def _gen_declaration(op: Dict) -> str:
    """Generate the method declaration line (inside the class body)."""
    method_name = _op_to_client_method(op["name"])
    params = _make_params(op, with_defaults=True)
    return_type = _make_return_type(op)
    http = op["method"].upper()
    path = op["path"]
    auth = op.get("authType", "none")

    comment = f"  // {http} {path}  [auth: {auth}]"
    params_str = ", ".join(params)
    return f"{comment}\n  {return_type} {method_name}({params_str});"


def _gen_implementation(op: Dict, service_name: str, models_dir: Optional[Path]) -> str:
    """Generate the inline method implementation."""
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
    auth_type = op.get("authType")
    consumes = op.get("consumes", "application/json")
    produces = op.get("produces", "application/json")
    response_model = op.get("responseModel")
    method = op["method"]
    path = op["path"]

    lines: List[str] = []
    lines.append(f"inline {return_type} {service_name}Client::{method_name}({params_str}) {{")

    # ── URL ──────────────────────────────────────────────────────────────────
    url = _url_expr(path, query_model, path_model, models_dir)
    lines.append(f"    const std::string url = baseUrl_ + {url};")

    # ── Auth headers ──────────────────────────────────────────────────────────
    if auth_type == "jwt":
        lines.append("    auto headers = jwtHeaders();")
    elif auth_type == "api_key":
        lines.append("    auto headers = apiKeyHeaders();")
    else:
        lines.append("    auto headers = noAuthHeaders();")

    # ── Optional HTTP headers ─────────────────────────────────────────────────
    for h in header_names:
        cpp_name = _header_to_cpp_param(h)
        lines.append(f'    if ({cpp_name}.has_value()) headers["{h}"] = *{cpp_name};')

    # ── Serialise request body ────────────────────────────────────────────────
    if body_model:
        if consumes == "application/x-protobuf":
            mime = "application/x-protobuf"
        else:
            mime = "application/json"
        if mime == "application/json":
            lines.append(f'    auto writeResult = {body_model}Validator::write<nlohmann::json>(req, "{mime}");')
            lines.append("    if (!writeResult.ok() || !writeResult.data.has_value()) {")
            error_ret = _make_error_return(op, 'writeResult.error.value_or("serialization error")', "0")
            lines.append(f"        return {error_ret};")
            lines.append("    }")
            lines.append("    const std::string serializedBody = writeResult.data->dump();")
        else:
            lines.append(f'    auto writeResult = {body_model}Validator::write<std::string>(req, "{mime}");')
            lines.append("    if (!writeResult.ok()) {")
            error_ret = _make_error_return(op, 'writeResult.error.value_or("serialization error")', "0")
            lines.append(f"        return {error_ret};")
            lines.append("    }")

    # ── HTTP call ─────────────────────────────────────────────────────────────
    if method == "get":
        lines.append("    const auto resp = transport_->get(url, headers, timeoutMs_);")
    elif method in ("post", "put", "patch"):
        if body_model:
            if consumes == "application/json":
                lines.append(f'    const auto resp = transport_->{method}(url, serializedBody, "{consumes}", headers, timeoutMs_);')
            else:
                lines.append(f'    const auto resp = transport_->{method}(url, *writeResult.data, "{consumes}", headers, timeoutMs_);')
        elif multipart_model:
            # Multipart is complex; emit a placeholder that still compiles
            lines.append(f"    // NOTE: multipart/form-data serialisation is not auto-generated.")
            lines.append(f"    // Build the multipart body manually and call transport_->post() directly.")
            lines.append(f"    const auto resp = transport_->{method}(url, \"\", \"multipart/form-data\", headers, timeoutMs_);")
        else:
            lines.append(f'    const auto resp = transport_->{method}(url, "", "application/json", headers, timeoutMs_);')
    else:
        lines.append(f"    const auto resp = transport_->{method}(url, headers, timeoutMs_);")

    # ── Check HTTP status ─────────────────────────────────────────────────────
    lines.append("    if (resp.statusCode != 200) {")
    error_ret = _make_error_return(op, '"HTTP " + std::to_string(resp.statusCode)')
    lines.append(f"        return {error_ret};")
    lines.append("    }")

    # ── Deserialise response ─────────────────────────────────────────────────
    if response_model:
        if produces == "application/x-protobuf":
            lines.append(f"    // NOTE: protobuf response — deserialise via ProtobufReader when available.")
            lines.append(f"    // For now falling back to JSON (works if server also speaks JSON).")
            lines.append(f"    return parseJsonResponse<{response_model}, {response_model}Validator>(resp);")
        else:
            lines.append(f"    return parseJsonResponse<{response_model}, {response_model}Validator>(resp);")
    else:
        lines.append("    return { std::nullopt, resp.statusCode };")

    lines.append("}")
    return "\n".join(lines)


# ---------------------------------------------------------------------------
# Collect all model includes
# ---------------------------------------------------------------------------

def _collect_includes(operations: List[Dict], models_dir: Optional[Path] = None) -> List[str]:
    """Return deduplicated #include lines for all referenced models."""
    seen: Set[str] = set()
    includes: List[str] = []

    def _add(line: str) -> None:
        if line not in seen:
            seen.add(line)
            includes.append(line)

    for op in operations:
        for key in ("responseModel", "bodyModel", "queryModel", "pathModel", "multipartModel"):
            model = op.get(key)
            if model:
                _add(_model_include(model, models_dir))
                _add(_validator_include(model, models_dir))

    return includes


# ---------------------------------------------------------------------------
# Main generator
# ---------------------------------------------------------------------------

def generate(spec: Dict, service_name: str, models_dir: Optional[Path],
             namespace: str = "boxpp") -> str:
    """Return the full content of {ServiceName}Client.hpp: one client class per HTTP server."""
    operations = _collect_operations(spec)
    if not operations:
        raise ValueError(f"No HTTP operations found in service spec '{service_name}'")

    model_includes = "\n".join(_collect_includes(operations, models_dir))
    out = [_prelude(service_name, model_includes, namespace)]
    servers: List[str] = []
    for op in operations:
        if op["server"] not in servers:
            servers.append(op["server"])
    for server in servers:
        ops = [op for op in operations if op["server"] == server]
        out.append(_client_class(service_name + _pascal(server), server, ops, models_dir))
    out.append(f"}}  // namespace {namespace}\n")
    return "".join(out)


def _pascal(name: str) -> str:
    return "".join(w[:1].upper() + w[1:] for w in re.split(r"[^0-9A-Za-z]+", name) if w)


def _prelude(service_name: str, model_includes: str, namespace: str) -> str:
    return f"""\
// =============================================================================
// Auto-generated by cpp_client_code_generator v{__version__} — DO NOT EDIT
// Source: {service_name}.yaml
//
// This header provides a type-safe C++ client for each HTTP server of
// {service_name}: {service_name}<Server>Client, one per resources.http name.
// Callers inject an IHttpTransport implementation (libcurl, mock, etc.) and
// call the typed methods instead of building raw HTTP requests.
// =============================================================================
#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>

// HTTP transport interface and client result types (IHttpTransport,
// HttpClientResponse, ClientResult<T>, ClientVoidResult)
#include <boxpp/client/http_transport.hpp>

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <boxpp/adapters/json/nlohmann/nlohmann_writer.hpp>
#include <nlohmann/json.hpp>
#include <boxpp/model/model_validator.hpp>

// ── Model headers ─────────────────────────────────────────────────────────────
{model_includes}

namespace {namespace} {{

"""


def _client_class(service_name: str, server: str, operations: List[Dict], models_dir: Optional[Path]) -> str:
    """The client of one HTTP server; service_name is the class's base name (DemoServiceAdmin)."""
    declarations = "\n\n".join(_gen_declaration(op) for op in operations)
    implementations = "\n\n".join(_gen_implementation(op, service_name, models_dir) for op in operations)
    return f"""\
// =============================================================================
// {service_name} Client
// =============================================================================

/// Auto-generated type-safe client for the '{server}' HTTP server (resources.http).
///
/// Usage:
///   auto transport = std::make_shared<MyCurlTransport>("https://host:port");
///   {service_name}Client client(transport,
///       /*jwtProvider=*/[] {{ return myAuthService.getToken(); }},
///       /*apiKey=*/"my-private-key");
///
///   auto result = client.getBuyInConfig();
///   if (result.ok()) {{ /* use *result.data */ }}
class {service_name}Client {{
public:
    /// Returns a fresh JWT bearer token string on each call.
    using JwtProvider = std::function<std::string()>;

    /// @param transport    HTTP transport implementation (required).
    /// @param jwtProvider  Called before each jwt-authenticated request.
    /// @param apiKey       Static key for api_key-authenticated requests.
    /// @param baseUrl      Optional base URL prefix (e.g. "https://host:8080").
    /// @param timeoutMs    Default request timeout (0 = no timeout).
    explicit {service_name}Client(
        std::shared_ptr<boxpp::IHttpTransport> transport,
        JwtProvider jwtProvider = {{}},
        std::string apiKey      = {{}},
        std::string baseUrl     = {{}},
        std::chrono::milliseconds timeoutMs = std::chrono::milliseconds{{10000}});

    // ── Endpoints ─────────────────────────────────────────────────────────────
{declarations}

private:
    // ── Auth header builders ──────────────────────────────────────────────────
    std::map<std::string, std::string> noAuthHeaders()  const;
    std::map<std::string, std::string> jwtHeaders()     const;
    std::map<std::string, std::string> apiKeyHeaders()  const;

    // ── Query string builder ──────────────────────────────────────────────────
    // Serialises a request model to JSON via its validator, then converts the
    // JSON key-value pairs into a URL query string (?k1=v1&k2=v2).
    template<typename QueryModel, typename QueryValidator>
    static std::string buildQueryString(const QueryModel& params);

    // ── Response parser ───────────────────────────────────────────────────────
    template<typename Model, typename Validator>
    static boxpp::ClientResult<Model> parseJsonResponse(const boxpp::HttpClientResponse& resp);

    std::shared_ptr<boxpp::IHttpTransport> transport_;
    JwtProvider                     jwtProvider_;
    std::string                     apiKey_;
    std::string                     baseUrl_;
    std::chrono::milliseconds       timeoutMs_;
}};

// =============================================================================
// Constructor
// =============================================================================

inline {service_name}Client::{service_name}Client(
    std::shared_ptr<boxpp::IHttpTransport> transport,
    JwtProvider jwtProvider,
    std::string apiKey,
    std::string baseUrl,
    std::chrono::milliseconds timeoutMs)
    : transport_(std::move(transport))
    , jwtProvider_(std::move(jwtProvider))
    , apiKey_(std::move(apiKey))
    , baseUrl_(std::move(baseUrl))
    , timeoutMs_(timeoutMs)
{{}}

// =============================================================================
// Auth header helpers
// =============================================================================

inline std::map<std::string, std::string> {service_name}Client::noAuthHeaders() const {{
    return {{}};
}}

inline std::map<std::string, std::string> {service_name}Client::jwtHeaders() const {{
    if (!jwtProvider_) return {{}};
    return {{ {{ "Authorization", "Bearer " + jwtProvider_() }} }};
}}

inline std::map<std::string, std::string> {service_name}Client::apiKeyHeaders() const {{
    if (apiKey_.empty()) return {{}};
    return {{ {{ "X-Api-Key", apiKey_ }} }};
}}

// =============================================================================
// Query string builder
// =============================================================================

template<typename QueryModel, typename QueryValidator>
inline std::string {service_name}Client::buildQueryString(const QueryModel& params) {{
    // Serialise to JSON via the same validator used on the server side, then
    // convert the JSON object to a URL query string.
    auto writeResult = QueryValidator::template write<nlohmann::json>(params, "application/json");
    if (!writeResult.ok() || !writeResult.data.has_value()) return "";
    const auto& j = *writeResult.data;
    if (j.empty() || !j.is_object()) return "";

    std::ostringstream qs;
    bool first = true;
    for (auto& [key, val] : j.items()) {{
        qs << (first ? "?" : "&");
        first = false;
        if (val.is_string()) {{
            qs << key << "=" << val.template get<std::string>();
        }} else if (!val.is_null()) {{
            qs << key << "=" << val.dump();
        }}
    }}
    return qs.str();
}}

// =============================================================================
// JSON response parser
// =============================================================================

template<typename Model, typename Validator>
inline boxpp::ClientResult<Model> {service_name}Client::parseJsonResponse(
    const boxpp::HttpClientResponse& resp) {{
    auto result = Validator::template create<boxpp::NlohmannJsonReader>(resp.body);
    if (!result.ok()) {{
        return {{ nullptr, result.error.value_or("response parse error"), resp.statusCode }};
    }}
    return {{ result.model, std::nullopt, resp.statusCode }};
}}

// =============================================================================
// Endpoint implementations
// =============================================================================

{implementations}

"""


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------

def _pop_namespace_arg(argv: List[str]) -> Tuple[List[str], str]:
    """Strip `--namespace=<ns>` / `--namespace <ns>` from argv (default: boxpp)."""
    rest: List[str] = []
    ns = "boxpp"
    i = 0
    while i < len(argv):
        arg = argv[i]
        if arg.startswith("--namespace="):
            ns = arg.split("=", 1)[1]
        elif arg == "--namespace" and i + 1 < len(argv):
            ns = argv[i + 1]
            i += 1
        else:
            rest.append(arg)
        i += 1
    return rest, ns


def main(argv: List[str]) -> int:
    argv, namespace = _pop_namespace_arg(argv)
    if len(argv) < 3 or len(argv) > 4:
        print("Usage: cpp_client_code_generator.py <service_spec.yaml> <output_dir> [<models_spec_dir>] [--namespace=<ns>]")
        return 1

    spec_path   = Path(argv[1])
    output_dir  = Path(argv[2])
    models_dir  = Path(argv[3]) if len(argv) == 4 else None

    spec = _load_yaml(spec_path)

    if spec.get("type") != "service":
        raise ValueError(
            f"'{spec_path.name}' must have 'type: service' (got type={spec.get('type')!r})"
        )

    service_name: str = spec.get("name", "")
    if not service_name:
        raise ValueError(f"Service spec '{spec_path.name}' must include a 'name' field")

    content = generate(spec, service_name, models_dir, namespace)

    output_dir.mkdir(parents=True, exist_ok=True)
    out_file = output_dir / f"{service_name}Client.hpp"

    # Atomic write (write to .tmp then rename)
    tmp_file = out_file.with_suffix(".hpp.tmp")
    tmp_file.write_text(content, encoding="utf-8")
    tmp_file.replace(out_file)

    print(f"[client_code_generator] Generated: {out_file}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
