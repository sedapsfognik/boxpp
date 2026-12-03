#!/usr/bin/env python3
"""js_client_code_generator.py — generates a TypeScript client from a service YAML spec.

Usage:
    python3 js_client_code_generator.py <service_spec.yaml> <output_dir> \\
        [<models_spec_dir>] [<enums_spec_dir>]

Generates:
    <output_dir>/<ServiceName>Client.ts

The generated client:
  - Has TypeScript interfaces for every referenced model (including transitive deps)
  - Has TypeScript string/numeric enums for every referenced enum type
  - Has a FetchTransport built-in implementation (native fetch, no extra deps)
  - Has an IHttpTransport interface so callers can inject mocks or custom adapters
  - Has typed ClientResult<T> / ClientVoidResult return types
  - Handles JWT and API-key auth automatically
  - Builds query strings, substitutes path variables, serialises JSON bodies
"""

__version__ = "1.0"

import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

from boxpp_types import TypeRegistry, load_registry_or_exit
from boxpp_models import flatten_model, is_derived_model

# Derived types (spec/types, boxpp's uuid/base64/timestamp/ms) travel as their
# root primitive; loaded in main() for the service spec.
_type_registry: TypeRegistry = TypeRegistry()

try:
    import yaml
except ImportError:
    print("ERROR: PyYAML is required.  Install with: pip install pyyaml")
    sys.exit(1)


# ---------------------------------------------------------------------------
# Shared YAML helpers
# ---------------------------------------------------------------------------

def _load_yaml(path: Path) -> Dict:
    with path.open(encoding="utf-8") as f:
        return yaml.safe_load(f)


# ---------------------------------------------------------------------------
# Operation parsing  (mirrors service_code_generator._collect_operations)
# ---------------------------------------------------------------------------

def _collect_operations(spec: Dict) -> List[Dict]:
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

        if not body_model:
            for p in parameters:
                if isinstance(p, dict):
                    schema = p.get("schema", {})
                    if isinstance(schema, dict):
                        ref = schema.get("$ref", "")
                        if isinstance(ref, str) and ref.startswith("#/definitions/"):
                            body_model = ref.rsplit("/", 1)[-1]

        auth_spec = op.get("authorization")
        auth_type = None
        if isinstance(auth_spec, dict):
            auth_type = auth_spec.get("type")

        operation: Dict = {
            "name": op_id,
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
        if auth_type:
            operation["authType"] = str(auth_type)
        if body_consumes:
            operation["consumes"] = body_consumes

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

        operation["server"] = server
        operations.append(operation)

    return operations


# ---------------------------------------------------------------------------
# TypeScript type mapping
# ---------------------------------------------------------------------------

_PRIMITIVES: Dict[str, str] = {
    "i8": "number", "i16": "number", "i32": "number", "i64": "number",
    "u8": "number", "u16": "number", "u32": "number", "u64": "number",
    "f32": "number", "f64": "number",
    "string": "string",
    "bool": "boolean",
    "boolean": "boolean",
}


def _yaml_type_to_ts(yaml_type: str,
                     known_models: Set[str],
                     known_enums: Set[str]) -> Tuple[str, bool]:
    """Return (TypeScript-type-string, is_optional).

    is_optional=True means the field should be declared as `field?: T`.
    """
    t = yaml_type.strip()

    # optional<T>
    m = re.match(r"^optional<(.+)>$", t)
    if m:
        inner, _ = _yaml_type_to_ts(m.group(1), known_models, known_enums)
        return inner, True

    # array<T>
    m = re.match(r"^array<(.+)>$", t)
    if m:
        inner, _ = _yaml_type_to_ts(m.group(1), known_models, known_enums)
        return f"{inner}[]", False

    if t in _PRIMITIVES:
        return _PRIMITIVES[t], False

    # Derived types (timestamp = milliseconds since the epoch → number, uuid → string, …)
    if t in _type_registry:
        return _PRIMITIVES[_type_registry.get(t).root], False

    if t in known_models or t in known_enums:
        return t, False

    # Unknown: treat as string (safe wire-format fallback)
    return "string", False


def _extract_type_ref(yaml_type: str) -> Optional[str]:
    """Return the bare name referenced by a YAML type (for BFS traversal)."""
    t = yaml_type.strip()
    m = re.match(r"^(?:optional|array)<(.+)>$", t)
    if m:
        return _extract_type_ref(m.group(1))
    if t not in _PRIMITIVES:
        return t
    return None


# ---------------------------------------------------------------------------
# Model / enum loading
# ---------------------------------------------------------------------------

def _find_model_yaml(name: str, models_dir: Path) -> Optional[Path]:
    for subdir in [models_dir, models_dir / "requests"]:
        p = subdir / f"{name}.yaml"
        if p.exists():
            return p
    return None


def _load_all_model_specs(models_dir: Path) -> Dict[str, Dict]:
    """Return a map of model-name → spec dict for all YAML files under models_dir."""
    result: Dict[str, Dict] = {}
    for yaml_file in models_dir.rglob("*.yaml"):
        spec = _load_yaml(yaml_file)
        name = spec.get("name")
        if name and is_derived_model(spec, _type_registry):
            # a derived model: every inherited field plus its own
            spec = flatten_model(yaml_file, _type_registry).data
        if name and spec.get("type") == "object":
            result[str(name)] = spec
    return result


def _load_all_enum_specs(enums_dir: Optional[Path]) -> Dict[str, Dict]:
    """Return a map of enum-name → spec dict for all YAML files under enums_dir."""
    if not enums_dir or not enums_dir.exists():
        return {}
    result: Dict[str, Dict] = {}
    for yaml_file in enums_dir.rglob("*.yaml"):
        spec = _load_yaml(yaml_file)
        name = spec.get("name")
        if name and "enum" in str(spec.get("type", "")):
            result[str(name)] = spec
    return result


def _collect_referenced_models(operations: List[Dict],
                                all_models: Dict[str, Dict],
                                all_enums: Dict[str, Dict]) -> List[str]:
    """BFS: start from models referenced directly by operations, expand transitively."""
    seen: Set[str] = set()
    queue: List[str] = []

    for op in operations:
        for key in ("bodyModel", "queryModel", "pathModel", "responseModel", "multipartModel"):
            m = op.get(key)
            if m and m not in seen and m in all_models:
                seen.add(m)
                queue.append(m)

    idx = 0
    while idx < len(queue):
        name = queue[idx]
        idx += 1
        spec = all_models.get(name)
        if not spec:
            continue
        for _field_name, field_info in (spec.get("properties") or {}).items():
            if not isinstance(field_info, dict):
                continue
            ref = _extract_type_ref(str(field_info.get("type", "")))
            if ref and ref not in seen:
                if ref in all_models:
                    seen.add(ref)
                    queue.append(ref)
                elif ref in all_enums:
                    seen.add(ref)   # enums handled separately

    return list(seen)


def _collect_referenced_enums(referenced_model_names: List[str],
                               all_models: Dict[str, Dict],
                               all_enums: Dict[str, Dict]) -> List[str]:
    """Find every enum name actually used by any field in the referenced models."""
    seen: Set[str] = set()
    for name in referenced_model_names:
        spec = all_models.get(name)
        if not spec:
            continue
        for _fn, fi in (spec.get("properties") or {}).items():
            if not isinstance(fi, dict):
                continue
            ref = _extract_type_ref(str(fi.get("type", "")))
            if ref and ref in all_enums:
                seen.add(ref)
    return sorted(seen)


# ---------------------------------------------------------------------------
# TypeScript code generation — model interfaces
# ---------------------------------------------------------------------------

def _gen_ts_interface(model_name: str,
                      spec: Dict,
                      known_models: Set[str],
                      known_enums: Set[str]) -> str:
    props = spec.get("properties") or {}
    description = spec.get("description", "")
    lines: List[str] = []
    if description:
        lines.append(f"/** {description} */")
    lines.append(f"export interface {model_name} {{")
    for field_name, field_info in props.items():
        if not isinstance(field_info, dict):
            continue
        yaml_type = str(field_info.get("type", "string"))
        ts_type, optional = _yaml_type_to_ts(yaml_type, known_models, known_enums)
        field_desc = field_info.get("description")
        if field_desc:
            lines.append(f"  /** {field_desc} */")
        q = "?" if optional else ""
        lines.append(f"  {field_name}{q}: {ts_type};")
    lines.append("}")
    return "\n".join(lines)


# ---------------------------------------------------------------------------
# TypeScript code generation — enums
# ---------------------------------------------------------------------------

def _gen_ts_enum(enum_name: str, spec: Dict) -> str:
    enum_type = str(spec.get("type", ""))
    description = spec.get("description", "")
    values: List[Dict] = spec.get("values", []) or []

    lines: List[str] = []
    if description:
        lines.append(f"/** {description} */")

    if "integer" in enum_type:
        # Generate a const enum (numeric) — values are the integer ids
        lines.append(f"export enum {enum_name} {{")
        for entry in values:
            if isinstance(entry, dict):
                for k, v in entry.items():
                    lines.append(f"  {k} = {v},")
        lines.append("}")
    else:
        # string_enum — values are string labels; use string literals
        lines.append(f"export type {enum_name} =")
        labels = []
        for entry in values:
            if isinstance(entry, dict):
                for k in entry.keys():
                    labels.append(f'  | "{k}"')
        lines.append("\n".join(labels) + ";")

    return "\n".join(lines)


# ---------------------------------------------------------------------------
# Naming helpers
# ---------------------------------------------------------------------------

def _op_to_method_name(op_name: str) -> str:
    name = op_name[len("handle"):] if op_name.startswith("handle") else op_name
    return name[0].lower() + name[1:] if name else name


def _header_to_camel(http_header: str) -> str:
    parts = http_header.split("-")
    return parts[0].lower() + "".join(p.capitalize() for p in parts[1:])


def _extract_path_vars(path: str) -> List[str]:
    return re.findall(r"\{(\w+)\}", path)


# ---------------------------------------------------------------------------
# Per-operation TypeScript generation
# ---------------------------------------------------------------------------

def _make_ts_params(op: Dict) -> List[str]:
    params: List[str] = []
    body_model = op.get("bodyModel")
    query_model = op.get("queryModel")
    path_model = op.get("pathModel")
    multipart_model = op.get("multipartModel")
    header_names: List[str] = op.get("headerNames", [])

    if body_model:
        params.append(f"req: {body_model}")
    if query_model:
        params.append(f"queryParams: {query_model}")
    if path_model:
        params.append(f"pathParams: {path_model}")
    if multipart_model:
        params.append(f"multipartData: {multipart_model}")
    for h in header_names:
        params.append(f"{_header_to_camel(h)}?: string")

    return params


def _make_ts_return_type(op: Dict) -> str:
    rm = op.get("responseModel")
    return f"Promise<ClientResult<{rm}>>" if rm else "Promise<ClientVoidResult>"


def _gen_url_expr(path: str,
                  query_model: Optional[str],
                  path_model: Optional[str],
                  model_fields: Dict[str, List[str]]) -> str:
    """Build a JS template-literal URL expression."""
    path_vars = _extract_path_vars(path)

    # Use double assertion (as unknown as Record<…>) to satisfy strict TS.
    QS = "PlayerPoolServiceClient.buildQueryString(queryParams as unknown as Record<string, unknown>)"

    if not path_vars:
        if query_model:
            return f'`{path}${{{QS}}}`'
        return f'"{path}"'

    # When the path has {vars}, use the correct param name:
    #   path_model  → parameter is called "pathParams"
    #   query_model → parameter is called "queryParams" (C++ generator convention)
    path_var_prefix = "pathParams" if path_model else "queryParams"

    # Replace {varName} with ${pathParams.varName} or ${queryParams.varName}
    js_path = re.sub(r"\{(\w+)\}", lambda m: f"${{{path_var_prefix}.{m.group(1)}}}", path)

    if query_model:
        return f'`{js_path}${{{QS}}}`'

    return f"`{js_path}`"


def _gen_ts_method(op: Dict,
                   service_name: str,
                   model_fields: Dict[str, List[str]]) -> str:
    method_name = _op_to_method_name(op["name"])
    params = _make_ts_params(op)
    return_type = _make_ts_return_type(op)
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
    lines.append(f"  // {method.upper()} {path}  [auth: {auth_type or 'none'}]")
    lines.append(f"  async {method_name}({params_str}): {return_type} {{")

    # URL
    url_expr = _gen_url_expr(path, query_model, path_model, model_fields)
    lines.append(f"    const url = {url_expr};")

    # Auth headers
    if auth_type == "jwt":
        lines.append("    const headers: Record<string, string> = await this.jwtHeaders();")
    elif auth_type == "api_key":
        lines.append("    const headers: Record<string, string> = this.apiKeyHeaders();")
    else:
        lines.append("    const headers: Record<string, string> = {};")

    # Optional request headers
    for h in header_names:
        camel = _header_to_camel(h)
        lines.append(f'    if ({camel} !== undefined) headers["{h}"] = {camel};')

    # HTTP call
    if method == "get":
        lines.append("    const resp = await this.transport.get(url, headers);")
    elif method in ("post", "put", "patch"):
        if body_model:
            if consumes == "application/x-protobuf":
                lines.append("    // NOTE: this endpoint uses protobuf encoding.")
                lines.append("    // The JS client sends JSON; ensure the server also accepts application/json.")
                lines.append(f'    const resp = await this.transport.post(url, JSON.stringify(req), "application/json", headers);')
            else:
                lines.append(f'    const resp = await this.transport.post(url, JSON.stringify(req), "application/json", headers);')
        elif multipart_model:
            lines.append("    // NOTE: multipart/form-data — build FormData manually if needed.")
            lines.append(f'    const resp = await this.transport.post(url, "", "multipart/form-data", headers);')
        else:
            lines.append(f'    const resp = await this.transport.post(url, "", "application/json", headers);')
    else:
        lines.append(f"    const resp = await this.transport.{method}(url, headers);")

    # Response handling
    if response_model:
        lines.append(f"    return {service_name}Client.parseJsonResponse<{response_model}>(resp);")
    else:
        lines.append("    if (resp.statusCode !== 200) {")
        lines.append('      return { error: `HTTP ${resp.statusCode}`, statusCode: resp.statusCode, ok: false };')
        lines.append("    }")
        lines.append("    return { error: null, statusCode: resp.statusCode, ok: true };")

    lines.append("  }")
    return "\n".join(lines)


# ---------------------------------------------------------------------------
# Main generator
# ---------------------------------------------------------------------------

def generate(spec: Dict,
             service_name: str,
             all_models: Dict[str, Dict],
             all_enums: Dict[str, Dict]) -> str:

    operations = _collect_operations(spec)
    if not operations:
        raise ValueError(f"No HTTP operations found in service spec '{service_name}'")

    # Collect which models and enums we need
    referenced_model_names = _collect_referenced_models(operations, all_models, all_enums)
    referenced_enum_names = _collect_referenced_enums(referenced_model_names, all_models, all_enums)

    known_models: Set[str] = set(referenced_model_names)
    known_enums: Set[str] = set(referenced_enum_names)

    # Sort alphabetically for deterministic output
    sorted_models = sorted(referenced_model_names)
    sorted_enums = sorted(referenced_enum_names)

    # ── Enum definitions ─────────────────────────────────────────────────────
    enum_block = "\n\n".join(
        _gen_ts_enum(name, all_enums[name])
        for name in sorted_enums
        if name in all_enums
    )

    # ── Interface definitions ─────────────────────────────────────────────────
    interface_block = "\n\n".join(
        _gen_ts_interface(name, all_models[name], known_models, known_enums)
        for name in sorted_models
        if name in all_models
    )

    # ── Endpoint method bodies ────────────────────────────────────────────────
    model_fields: Dict[str, List[str]] = {}
    for name, mspec in all_models.items():
        model_fields[name] = list((mspec.get("properties") or {}).keys())

    servers: List[str] = []
    for op in operations:
        if op["server"] not in servers:
            servers.append(op["server"])
    classes = []
    for server in servers:
        class_name = service_name + "".join(w[:1].upper() + w[1:] for w in re.split(r"[^0-9A-Za-z]+", server) if w)
        method_bodies = "\n\n".join(_gen_ts_method(op, class_name, model_fields)
                                     for op in operations if op["server"] == server)
        classes.append(_client_class(class_name, server, method_bodies))

    enum_section = f"""// =============================================================================
// Enums
// =============================================================================

{enum_block}
""" if enum_block else ""

    return f"""\
// =============================================================================
// Auto-generated by js_client_code_generator v{__version__} — DO NOT EDIT
// Source: {service_name}.yaml
//
// TypeScript clients for {service_name}: {service_name}<Server>Client, one per
// HTTP server (resources.http).
// No runtime dependencies beyond native fetch (Node 18+ / browsers).
// For older Node, polyfill fetch or implement IHttpTransport with node-fetch.
// =============================================================================

{enum_section}// =============================================================================
// Model Interfaces
// =============================================================================

{interface_block}

// =============================================================================
// Transport Abstraction
// =============================================================================

/** Raw HTTP response returned by IHttpTransport. */
export interface HttpClientResponse {{
  statusCode: number;
  contentType: string;
  body: string;
}}

/**
 * Minimal synchronous HTTP transport interface.
 * Implement once per HTTP library; reuse across all generated clients.
 * Swap for a mock in unit tests.
 */
export interface IHttpTransport {{
  get(url: string, headers: Record<string, string>): Promise<HttpClientResponse>;
  post(
    url: string,
    body: string,
    contentType: string,
    headers: Record<string, string>,
  ): Promise<HttpClientResponse>;
}}

/**
 * Built-in transport implementation using the native fetch API.
 * Works in browsers, Deno, and Node.js 18+.
 */
export class FetchTransport implements IHttpTransport {{
  constructor(private readonly baseUrl: string = "") {{}}

  async get(url: string, headers: Record<string, string>): Promise<HttpClientResponse> {{
    const resp = await fetch(this.baseUrl + url, {{ headers }});
    return {{
      statusCode: resp.status,
      contentType: resp.headers.get("content-type") ?? "",
      body: await resp.text(),
    }};
  }}

  async post(
    url: string,
    body: string,
    contentType: string,
    headers: Record<string, string>,
  ): Promise<HttpClientResponse> {{
    const resp = await fetch(this.baseUrl + url, {{
      method: "POST",
      headers: {{ ...headers, "Content-Type": contentType }},
      body,
    }});
    return {{
      statusCode: resp.status,
      contentType: resp.headers.get("content-type") ?? "",
      body: await resp.text(),
    }};
  }}
}}

// =============================================================================
// Result Types
// =============================================================================

/** Result for endpoints that return a typed response model. */
export interface ClientResult<T> {{
  data: T | null;
  error: string | null;
  statusCode: number;
  ok: boolean;
}}

/** Result for endpoints that return no response body. */
export interface ClientVoidResult {{
  error: string | null;
  statusCode: number;
  ok: boolean;
}}

""" + "\n".join(classes)


def _client_class(service_name: str, server: str, method_bodies: str) -> str:
    """The client of one HTTP server; service_name is the class's base name (DemoServiceAdmin)."""
    return f"""\
// =============================================================================
// {service_name} Client
// =============================================================================

/**
 * Auto-generated type-safe client for the '{server}' HTTP server (resources.http).
 *
 * @example
 * ```ts
 * const client = new {service_name}Client({{
 *   transport: new FetchTransport("https://api.example.com"),
 *   jwtProvider: () => authService.getToken(),
 *   apiKey: "my-private-key",
 * }});
 *
 * const result = await client.getBuyInConfig();
 * if (result.ok) console.log(result.data);
 * ```
 */
export class {service_name}Client {{
  private readonly transport: IHttpTransport;
  private readonly jwtProvider?: () => string | Promise<string>;
  private readonly apiKey?: string;

  constructor(options: {{
    transport: IHttpTransport;
    /** Called before each JWT-authenticated request to obtain a fresh token. */
    jwtProvider?: () => string | Promise<string>;
    /** Static key sent as X-Api-Key for api_key-authenticated endpoints. */
    apiKey?: string;
  }}) {{
    this.transport = options.transport;
    this.jwtProvider = options.jwtProvider;
    this.apiKey = options.apiKey;
  }}

  // ── Auth helpers ───────────────────────────────────────────────────────────

  private async jwtHeaders(): Promise<Record<string, string>> {{
    if (!this.jwtProvider) return {{}};
    const token = await this.jwtProvider();
    return {{ Authorization: `Bearer ${{token}}` }};
  }}

  private apiKeyHeaders(): Record<string, string> {{
    if (!this.apiKey) return {{}};
    return {{ "X-Api-Key": this.apiKey }};
  }}

  // ── Utilities ──────────────────────────────────────────────────────────────

  /**
   * Serialises an object to a URL query string.
   * Null/undefined values are omitted.  Arrays are repeated: `k=1&k=2`.
   */
  private static buildQueryString(params: Record<string, unknown>): string {{
    const entries: string[] = [];
    for (const [key, value] of Object.entries(params)) {{
      if (value === null || value === undefined) continue;
      if (Array.isArray(value)) {{
        for (const item of value) {{
          entries.push(`${{encodeURIComponent(key)}}=${{encodeURIComponent(String(item))}}`);
        }}
      }} else {{
        entries.push(`${{encodeURIComponent(key)}}=${{encodeURIComponent(String(value))}}`);
      }}
    }}
    return entries.length ? "?" + entries.join("&") : "";
  }}

  private static parseJsonResponse<T>(resp: HttpClientResponse): ClientResult<T> {{
    if (resp.statusCode !== 200) {{
      return {{ data: null, error: `HTTP ${{resp.statusCode}}`, statusCode: resp.statusCode, ok: false }};
    }}
    try {{
      const data = JSON.parse(resp.body) as T;
      return {{ data, error: null, statusCode: resp.statusCode, ok: true }};
    }} catch (e) {{
      return {{ data: null, error: `JSON parse error: ${{e}}`, statusCode: resp.statusCode, ok: false }};
    }}
  }}

  // ── Endpoints ──────────────────────────────────────────────────────────────

{method_bodies}
}}
"""


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------

def main(argv: List[str]) -> int:
    if len(argv) < 3 or len(argv) > 5:
        print(
            "Usage: js_client_code_generator.py <service_spec.yaml> <output_dir> "
            "[<models_spec_dir>] [<enums_spec_dir>]"
        )
        return 1

    spec_path   = Path(argv[1])
    output_dir  = Path(argv[2])
    models_dir  = Path(argv[3]) if len(argv) >= 4 else None
    enums_dir   = Path(argv[4]) if len(argv) >= 5 else None

    global _type_registry
    _type_registry = load_registry_or_exit(str(spec_path))
    spec = _load_yaml(spec_path)

    if spec.get("type") != "service":
        raise ValueError(
            f"'{spec_path.name}' must have 'type: service' (got type={spec.get('type')!r})"
        )

    service_name: str = spec.get("name", "")
    if not service_name:
        raise ValueError(f"Service spec '{spec_path.name}' must include a 'name' field")

    all_models = _load_all_model_specs(models_dir) if models_dir and models_dir.exists() else {}
    all_enums  = _load_all_enum_specs(enums_dir)

    content = generate(spec, service_name, all_models, all_enums)

    output_dir.mkdir(parents=True, exist_ok=True)
    out_file = output_dir / f"{service_name}Client.ts"

    tmp_file = out_file.with_suffix(".ts.tmp")
    tmp_file.write_text(content, encoding="utf-8")
    tmp_file.replace(out_file)

    print(f"[js_client_code_generator] Generated: {out_file}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
