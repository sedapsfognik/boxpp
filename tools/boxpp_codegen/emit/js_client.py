"""The TypeScript HTTP client of a service: `<Service>Client.ts`, one class per HTTP server.

    boxpp js-client <spec.yaml> -o <dir> [--models <models dir>] [--enums <enums dir>]

It has an interface for every model the endpoints use (and the models those use),
the enums they name, a FetchTransport (native fetch) and an HttpTransport to inject
another. Methods return ClientResult<T> / ClientVoidResult, add JWT or API-key auth,
build the query string, fill path parameters and write JSON bodies.
"""


import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

from boxpp_codegen.common.output import banner, write_file
from boxpp_codegen.common.naming import pascal
from boxpp_codegen.spec.service import SPEC_PATH_KEY, http_operations, load_service_spec
from boxpp_codegen.spec.types import TypeRegistry, load_registry_or_exit
from boxpp_codegen.spec.enums import enum_values
from boxpp_codegen.spec.models import flatten_model, is_derived_model, load_spec

# Derived types (spec/types, boxpp's uuid/base64/timestamp/ms) travel as their
# root primitive; loaded in run() for the service spec.
_type_registry: TypeRegistry = TypeRegistry()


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

def _load_all_model_specs(models_dir: Path) -> Dict[str, Dict]:
    """Return a map of model-name → spec dict for all YAML files under models_dir."""
    result: Dict[str, Dict] = {}
    for yaml_file in models_dir.rglob("*.yaml"):
        spec = load_spec(yaml_file)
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
        spec = load_spec(yaml_file)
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
        # string_enum — values are string labels (a mapped value's wire string); use string literals
        lines.append(f"export type {enum_name} =")
        names, mapped = enum_values(spec, enum_name)
        labels = [f'  | "{mapped.get(value_name, value_name)}"' for value_name, _ in names]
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
        params.append(f"req: {body_model}[]" if op.get("bodyArray") else f"req: {body_model}")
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
    if rm and op.get("responseArray"):
        rm += "[]"
    if rm and op.get("responseOptional"):
        rm += " | null"
    return f"Promise<ClientResult<{rm}>>" if rm else "Promise<ClientVoidResult>"


def _gen_url_expr(path: str,
                  query_model: Optional[str],
                  path_model: Optional[str],
                  class_name: str) -> str:
    """Build a JS template-literal URL expression."""
    path_vars = _extract_path_vars(path)

    # The query model also holds the path parameters: they go into the path,
    # not the query string. The double assertion (as unknown as Record<…>)
    # satisfies strict TS.
    in_path = "" if path_model or not path_vars else ", [" + ", ".join(f'"{v}"' for v in path_vars) + "]"
    QS = f"{class_name}Client.buildQueryString(queryParams as unknown as Record<string, unknown>{in_path})"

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


def _gen_ts_method(op: Dict, service_name: str) -> str:
    method_name = _op_to_method_name(op["name"])
    params = _make_ts_params(op)
    return_type = _make_ts_return_type(op)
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
    place = (("bearer" if auth["place"] == "bearer" else f"{auth['place']} {auth['name']}") if auth else "")
    lines.append(f"  // {method.upper()} {path}  [auth: {auth['credential'] + '(' + place + ')' if auth else 'none'}]")
    lines.append(f"  async {method_name}({params_str}): {return_type} {{")

    # URL
    url_expr = _gen_url_expr(path, query_model, path_model, service_name)
    # The credential goes where the endpoint's `auth:` says (the key, or a token of the JWT provider).
    credential = ("this.apiKey" if auth["credential"] == "key" else "await this.jwtToken()") if auth else ""
    _name = f"{service_name}Client."
    if auth and auth["place"] == "query":
        lines.append(f'    const url = {_name}withCredentialParameter({url_expr}, "{auth["name"]}", {credential});')
    else:
        lines.append(f"    const url = {url_expr};")
    if auth and auth["place"] == "header":
        lines.append(f'    const headers: Record<string, string> = {_name}credentialHeader("{auth["name"]}", {credential});')
    elif auth and auth["place"] == "bearer":
        lines.append(f'    const headers: Record<string, string> = {_name}credentialHeader("authorization", {_name}bearer({credential}));')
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
            lines.append(f'    const resp = await this.transport.{method}(url, JSON.stringify(req), "application/json", headers);')
        elif multipart_model:
            lines.append("    // NOTE: multipart/form-data — build FormData manually if needed.")
            lines.append(f'    const resp = await this.transport.{method}(url, "", "multipart/form-data", headers);')
        else:
            lines.append(f'    const resp = await this.transport.{method}(url, "", "application/json", headers);')
    else:
        lines.append(f"    const resp = await this.transport.{method}(url, headers);")

    # Response handling: the spec's success status; any other status it knows (declared, or boxpp's
    # own 400/401/500) is an error with its Error message, one it doesn't know is reported as such.
    success = op.get("successStatus", 200)
    known = sorted({r["code"] for r in op.get("responses") or []} | set(op.get("derivedStatuses") or []))
    declared = "[" + ", ".join(str(c) for c in known if c != success) + "]"
    if response_model:
        list_suffix = "[]" if op.get("responseArray") else (" | null" if op.get("responseOptional") else "")
        lines.append(f"    return {service_name}Client.parseJsonResponse<{response_model}{list_suffix}>(resp, {success}, {declared});")
    else:
        lines.append(f"    if (resp.statusCode !== {success}) {{")
        lines.append(f"      return {{ error: {service_name}Client.errorOf(resp, {declared}), statusCode: resp.statusCode, ok: false }};")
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

    operations = http_operations(spec)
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
    servers: List[str] = []
    for op in operations:
        if op["server"] not in servers:
            servers.append(op["server"])
    classes = []
    for server in servers:
        class_name = service_name + pascal(server)
        method_bodies = "\n\n".join(_gen_ts_method(op, class_name)
                                     for op in operations if op["server"] == server)
        classes.append(_client_class(class_name, server, method_bodies))

    enum_section = f"""// =============================================================================
// Enums
// =============================================================================

{enum_block}
""" if enum_block else ""

    return f"""\
{banner("js-client", Path(spec[SPEC_PATH_KEY]).name)}
// =============================================================================
// TypeScript clients for {service_name}: {service_name}<Server>Client, one per
// HTTP server (resources.http).
// No runtime dependencies beyond native fetch (Node 18+ / browsers).
// For older Node, polyfill fetch or implement HttpTransport with node-fetch.
// =============================================================================

{enum_section}// =============================================================================
// Model Interfaces
// =============================================================================

{interface_block}

// =============================================================================
// Transport Abstraction
// =============================================================================

/** Raw HTTP response returned by HttpTransport. */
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
export interface HttpTransport {{
  get(url: string, headers: Record<string, string>): Promise<HttpClientResponse>;
  delete(url: string, headers: Record<string, string>): Promise<HttpClientResponse>;
  post(url: string, body: string, contentType: string, headers: Record<string, string>): Promise<HttpClientResponse>;
  put(url: string, body: string, contentType: string, headers: Record<string, string>): Promise<HttpClientResponse>;
  patch(url: string, body: string, contentType: string, headers: Record<string, string>): Promise<HttpClientResponse>;
}}

/**
 * Built-in transport implementation using the native fetch API.
 * Works in browsers, Deno, and Node.js 18+.
 */
export class FetchTransport implements HttpTransport {{
  constructor(private readonly baseUrl: string = "") {{}}

  get(url: string, headers: Record<string, string>): Promise<HttpClientResponse> {{
    return this.send("GET", url, headers);
  }}

  delete(url: string, headers: Record<string, string>): Promise<HttpClientResponse> {{
    return this.send("DELETE", url, headers);
  }}

  post(url: string, body: string, contentType: string, headers: Record<string, string>): Promise<HttpClientResponse> {{
    return this.send("POST", url, {{ ...headers, "Content-Type": contentType }}, body);
  }}

  put(url: string, body: string, contentType: string, headers: Record<string, string>): Promise<HttpClientResponse> {{
    return this.send("PUT", url, {{ ...headers, "Content-Type": contentType }}, body);
  }}

  patch(url: string, body: string, contentType: string, headers: Record<string, string>): Promise<HttpClientResponse> {{
    return this.send("PATCH", url, {{ ...headers, "Content-Type": contentType }}, body);
  }}

  private async send(
    method: string,
    url: string,
    headers: Record<string, string>,
    body?: string,
  ): Promise<HttpClientResponse> {{
    const resp = await fetch(this.baseUrl + url, {{ method, headers, body }});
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
 *   jwtProvider: () => authService.getToken(),   // endpoints with `auth: jwt(…)`
 *   apiKey: "my-private-key",                    // endpoints with `auth: key(…)`
 * }});
 *
 * const result = await client.getBuyInConfig();
 * if (result.ok) console.log(result.data);
 * ```
 */
export class {service_name}Client {{
  private readonly transport: HttpTransport;
  private readonly jwtProvider?: () => string | Promise<string>;
  private readonly apiKey?: string;

  constructor(options: {{
    transport: HttpTransport;
    /** Called before each request to an endpoint with `auth: jwt(…)` to obtain a fresh token. */
    jwtProvider?: () => string | Promise<string>;
    /** Sent where an endpoint's `auth: key(…)` says (a header, a query parameter, or Bearer). */
    apiKey?: string;
  }}) {{
    this.transport = options.transport;
    this.jwtProvider = options.jwtProvider;
    this.apiKey = options.apiKey;
  }}

  // ── Auth helpers ───────────────────────────────────────────────────────────

  private async jwtToken(): Promise<string | undefined> {{
    return this.jwtProvider ? await this.jwtProvider() : undefined;
  }}

  private static credentialHeader(name: string, credential?: string): Record<string, string> {{
    return credential ? {{ [name]: credential }} : {{}};
  }}

  private static bearer(credential?: string): string | undefined {{
    return credential ? `Bearer ${{credential}}` : undefined;
  }}

  private static withCredentialParameter(url: string, name: string, credential?: string): string {{
    if (!credential) return url;
    return url + (url.includes("?") ? "&" : "?") + `${{encodeURIComponent(name)}}=${{encodeURIComponent(credential)}}`;
  }}

  // ── Utilities ──────────────────────────────────────────────────────────────

  /**
   * Serialises an object to a URL query string.
   * Null/undefined values are omitted.  Arrays are repeated: `k=1&k=2`.
   */
  private static buildQueryString(params: Record<string, unknown>, inPath: string[] = []): string {{
    const entries: string[] = [];
    for (const [key, value] of Object.entries(params)) {{
      if (value === null || value === undefined || inPath.includes(key)) continue;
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

  // "HTTP <status>: <the Error body's message>"; a status the spec doesn't declare says so.
  private static errorOf(resp: HttpClientResponse, declared: number[]): string {{
    const message = `HTTP ${{resp.statusCode}}`;
    if (!declared.includes(resp.statusCode)) {{
      return `${{message}}, which the spec doesn't declare`;
    }}
    try {{
      const body = JSON.parse(resp.body);
      return typeof body?.error === "string" ? `${{message}}: ${{body.error}}` : message;
    }} catch {{
      return message;
    }}
  }}

  private static parseJsonResponse<T>(resp: HttpClientResponse, success: number, declared: number[]): ClientResult<T> {{
    if (resp.statusCode !== success) {{
      return {{ data: null, error: {service_name}Client.errorOf(resp, declared), statusCode: resp.statusCode, ok: false }};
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

def run(spec_path: Path, out_dir: Path, models_dir: Optional[Path] = None, enums_dir: Optional[Path] = None) -> None:
    global _type_registry
    spec_path = Path(spec_path)
    _type_registry = load_registry_or_exit(str(spec_path))
    spec = load_service_spec(spec_path)
    models_dir = Path(models_dir) if models_dir else None
    all_models = _load_all_model_specs(models_dir) if models_dir and models_dir.exists() else {}
    all_enums = _load_all_enum_specs(Path(enums_dir) if enums_dir else None)
    out_file = Path(out_dir) / f"{spec['name']}Client.ts"
    write_file(out_file, generate(spec, spec["name"], all_models, all_enums))
    print(f"Generated: {out_file}")
