#!/usr/bin/env python3
"""qml_client_code_generator.py — generates QML-compatible .js clients from service YAML specs.

Usage:
    python3 qml_client_code_generator.py <service_spec.yaml> <output_dir> \\
        [<models_spec_dir>] [<enums_spec_dir>] [<models_output_dir>]

Generates:
    <output_dir>/<ServiceName>Client.js          — HTTP transport functions
    <models_output_dir>/<ServiceName>Models.js   — model factory functions (if models_output_dir given)

The generated client file:
  - Uses .pragma library + QML .import directives
  - Uses Request.js (XMLHttpRequest) as transport — no extra deps
  - JWT auth is injected automatically by Request.sendRequest
  - Returns results via callbacks:  function(result)
        result = { ok: bool, statusCode: number, data: Object|null, error: string|null }
  - Handles path variables, query params, JSON bodies
  - Works with Qt/QML JavaScript module system (Qt 5.12+)

The generated models file:
  - Uses .pragma library (no imports needed — pure factory functions)
  - One factory function per request-body model referenced by the service
  - Required fields are positional parameters; optional fields go in trailing opts object
  - Import in app code:  .import "qrc:/src/js/generated/models/<ServiceName>Models.js" as Models
"""

__version__ = "1.0"

import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

try:
    import yaml
except ImportError:
    print("ERROR: PyYAML is required.  pip install pyyaml")
    sys.exit(1)


# ---------------------------------------------------------------------------
# YAML helpers
# ---------------------------------------------------------------------------

def _load_yaml(path: Path) -> Dict:
    with path.open(encoding="utf-8") as f:
        return yaml.safe_load(f)


def _load_all_model_specs(models_dir: Optional[Path]) -> Dict[str, Dict]:
    if not models_dir or not models_dir.exists():
        return {}
    result: Dict[str, Dict] = {}
    for f in models_dir.rglob("*.yaml"):
        spec = _load_yaml(f)
        name = spec.get("name")
        if name and spec.get("type") == "object":
            result[str(name)] = spec
    return result


def _load_all_enum_specs(enums_dir: Optional[Path]) -> Dict[str, Dict]:
    if not enums_dir or not enums_dir.exists():
        return {}
    result: Dict[str, Dict] = {}
    for f in enums_dir.rglob("*.yaml"):
        spec = _load_yaml(f)
        name = spec.get("name")
        if name and "enum" in str(spec.get("type", "")):
            result[str(name)] = spec
    return result


# ---------------------------------------------------------------------------
# Operation parsing  (mirrors js_client_code_generator._collect_operations)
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

        auth_spec = op.get("authorization")
        auth_type = None
        if isinstance(auth_spec, dict):
            auth_type = auth_spec.get("type")

        operation: Dict = {
            "name":        op_id,
            "method":      method,
            "path":        path,
            "headerNames": header_names,
            "authType":    auth_type,
        }
        if body_model:
            operation["bodyModel"] = body_model
            operation["bodyConsumes"] = body_consumes or "application/json"
        if query_model:
            operation["queryModel"] = query_model
        if path_model:
            operation["pathModel"] = path_model
        if multipart_model:
            operation["multipartModel"] = multipart_model

        # Response model
        responses = op.get("responses", {})
        if isinstance(responses, dict):
            success = responses.get("200", {})
            if isinstance(success, dict):
                for k, v in success.items():
                    if k.startswith("application/") and isinstance(v, str):
                        operation["responseModel"] = v
                        break
                else:
                    # schema.$ref fallback
                    schema = success.get("schema", {})
                    if isinstance(schema, dict):
                        ref = schema.get("$ref")
                        if ref:
                            operation["responseModel"] = str(ref)

        operation["server"] = server
        operations.append(operation)

    return operations


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

def _fn_name(op_id: str) -> str:
    """handleRequestDeposit → requestDeposit"""
    name = op_id[len("handle"):] if op_id.startswith("handle") else op_id
    return name[0].lower() + name[1:] if name else name


def _extract_path_vars(path: str) -> List[str]:
    return re.findall(r"\{(\w+)\}", path)


def _js_method(http_method: str) -> str:
    return {"get": "Request.GET", "post": "Request.POST", "delete": "Request.DELETE"}.get(
        http_method.lower(), f'"{http_method.upper()}"'
    )


# ---------------------------------------------------------------------------
# Per-operation code generation
# ---------------------------------------------------------------------------

def _build_fn_params(op: Dict) -> List[str]:
    """Return the JS parameter names for the generated function (no types)."""
    params: List[str] = []
    if op.get("bodyModel") or op.get("multipartModel"):
        params.append("body")
    if op.get("queryModel"):
        params.append("queryParams")
    if op.get("pathModel"):
        params.append("pathParams")
    params.append("callback")
    return params


def _build_url_expr(op: Dict) -> str:
    """Build the JS expression passed to Request.sendRequest as the URL arg."""
    path = op["path"]
    path_vars = _extract_path_vars(path)

    if not path_vars:
        url_str = f'"{path}"'
    else:
        # Substitute {varName} with JS template-literal interpolation.
        # The variable prefix depends on whether a dedicated path model exists.
        prefix = "pathParams" if op.get("pathModel") else "queryParams"
        js_path = re.sub(r"\{(\w+)\}", lambda m: f"${{{prefix}.{m.group(1)}}}", path)
        url_str = f"`{js_path}`"

    return f'[SETS.Settings.getValue("api_address"), {{ url: {url_str} }}]'


def _gen_function(op: Dict) -> str:
    """Generate the complete JS function block for one operation."""
    fn = _fn_name(op["name"])
    fn_params = _build_fn_params(op)
    fn_params_str = ", ".join(fn_params)

    method = op["method"]
    auth_type = op.get("authType", "none") or "none"
    body_model = op.get("bodyModel")
    query_model = op.get("queryModel")
    multipart_model = op.get("multipartModel")
    has_response = bool(op.get("responseModel"))
    consumes = op.get("bodyConsumes", "application/json")

    url_expr = _build_url_expr(op)

    # Build the sendRequest call arguments:
    #   sendRequest(url, method, type, callback [, body] [, params])
    send_body = "null"
    send_query = "null"

    if body_model:
        send_body = "body"
    elif multipart_model:
        # multipart — pass the body object; server handles encoding
        # Note: Request.js sends it as JSON; for real multipart, extend Request.js
        send_body = "body"

    if query_model and not _extract_path_vars(op["path"]):
        # only pass query as params when there are no path vars consuming queryParams
        send_query = "queryParams"
    elif query_model and op.get("pathModel"):
        send_query = "queryParams"

    # Trailing null args can be omitted
    call_args = f"_url, {_js_method(method)}, Request.Type.async, function(status, response) {{\n"
    call_args += f"        _respond(status, response, {'true' if has_response else 'false'}, callback)\n"
    call_args += f"    }}"
    if send_body != "null" or send_query != "null":
        call_args += f", {send_body}"
        if send_query != "null":
            call_args += f", {send_query}"

    # Compose doc comment
    summary = f"{method.upper()} {op['path']}  [{auth_type}]"
    req_doc = ""
    if body_model:
        req_doc += f"\n// Request body: {body_model}"
        if consumes != "application/json":
            req_doc += f"  ({consumes} — serialised as JSON by this client)"
    if multipart_model:
        req_doc += f"\n// Request body: {multipart_model}  (multipart — sent as JSON; see note above)"
    if query_model:
        req_doc += f"\n// Query params: {query_model}"
    if op.get("pathModel"):
        req_doc += f"\n// Path params:  {op['pathModel']}"
    response_model = op.get("responseModel")
    if response_model:
        req_doc += f"\n// Response:     {response_model} → result.data"
    else:
        req_doc += "\n// Response:     none → result.data is null"

    if auth_type == "api_key":
        req_doc += "\n// NOTE: this endpoint uses API-key auth; X-Api-Key is NOT set automatically."

    return (
        f"// {summary}{req_doc}\n"
        f"function {fn}({fn_params_str}) {{\n"
        f"    const _url = {url_expr}\n"
        f"    Request.sendRequest({call_args})\n"
        f"}}"
    )


# ---------------------------------------------------------------------------
# Model factory generation
# ---------------------------------------------------------------------------

def _is_optional_field(spec_type: str) -> bool:
    return bool(re.match(r"^optional<.+>$", str(spec_type).strip()))


def _gen_model_factory(model_name: str, model_spec: Dict) -> str:
    """Generate a JS factory function for a model spec.

    Required fields become positional parameters.
    Optional fields are collected in a trailing ``opts`` object.

    Example output:
        // Required: amount, money_type, currency, payment_provider_id
        // Optional: card_number, platform, first_name, last_name, ...
        function DepositPaymentParams(amount, money_type, currency, payment_provider_id, opts) {
            var body = { amount: amount, money_type: money_type, ... }
            if (opts !== undefined) {
                if (opts.card_number !== undefined) body.card_number = opts.card_number
                ...
            }
            return body
        }
    """
    properties: Dict = model_spec.get("properties") or {}
    required: List[str] = []
    optional: List[str] = []

    for field_name, field_spec in properties.items():
        if not isinstance(field_spec, dict):
            continue
        spec_type = str(field_spec.get("type", ""))
        if _is_optional_field(spec_type):
            optional.append(field_name)
        else:
            required.append(field_name)

    sig_params = required + (["opts"] if optional else [])
    req_kv     = ", ".join(f"{f}: {f}" for f in required)
    doc_req    = ", ".join(required) if required else "(none)"
    doc_opt    = ", ".join(optional) if optional else "(none)"

    lines = [
        f"// Required: {doc_req}",
        f"// Optional: {doc_opt}",
        f"function {model_name}({', '.join(sig_params)}) {{",
        f"    var body = {{ {req_kv} }}",
    ]
    if optional:
        lines.append("    if (opts !== undefined) {")
        for f in optional:
            lines.append(f"        if (opts.{f} !== undefined) body.{f} = opts.{f}")
        lines.append("    }")
    lines += [
        "    return body",
        "}",
    ]
    return "\n".join(lines)


def _collect_body_model_names(operations: List[Dict]) -> List[str]:
    """Return unique body model names referenced by operations, in order."""
    seen: Set[str] = set()
    result: List[str] = []
    for op in operations:
        name = op.get("bodyModel") or op.get("multipartModel")
        if name and name not in seen:
            seen.add(name)
            result.append(name)
    return result


# ---------------------------------------------------------------------------
# File generation
# ---------------------------------------------------------------------------

def generate(spec: Dict, service_name: str, model_specs: Optional[Dict[str, Dict]] = None) -> str:
    """Generate the client JS file (HTTP transport only — no model factories)."""
    operations = _collect_operations(spec)
    if not operations:
        raise ValueError(f"No HTTP operations found in '{service_name}'")

    fn_blocks = "\n\n".join(_gen_function(op) for op in operations)

    return f"""\
.pragma library
.import "../Request.js" as Request
.import ltd.dopaminelabs.settings 1.0 as SETS

// =============================================================================
// Auto-generated by qml_client_code_generator v{__version__} — DO NOT EDIT
// Source: {service_name}.yaml
//
// QML/JS client for {service_name}.
// Transport:  Request.js (XMLHttpRequest via Qt/QML)
// Auth:       JWT tokens are injected automatically by Request.sendRequest
//             via UM.UserModel.jwt — no extra setup needed in callers.
//
// Every function takes a callback(result) where:
//   result.ok         boolean  — true if HTTP 200
//   result.statusCode number   — raw HTTP status
//   result.data       Object   — parsed JSON response body, or null
//   result.error      string   — error message, or null on success
//
// Model factory functions for building request bodies live in:
//   {service_name}Models.js  (same generated/qml/models/ directory as .qml models)
// =============================================================================

{fn_blocks}

// ── Internal helpers ──────────────────────────────────────────────────────────

function _respond(status, response, hasBody, callback) {{
    var ok    = (status === Request.StatusOk)
    var data  = null
    var error = null
    if (hasBody && ok) {{
        try {{ data = JSON.parse(response) }}
        catch (e) {{ ok = false; error = "JSON parse error: " + e }}
    }} else if (!ok) {{
        error = "HTTP " + status
    }}
    callback({{ ok: ok, statusCode: status, data: data, error: error }})
}}
"""


def generate_models_js(spec: Dict, service_name: str, model_specs: Dict[str, Dict]) -> str:
    """Generate a standalone .js file with model factory functions for this service."""
    operations = _collect_operations(spec)

    factory_blocks: List[str] = []
    for model_name in _collect_body_model_names(operations):
        ms = model_specs.get(model_name)
        if ms:
            factory_blocks.append(_gen_model_factory(model_name, ms))

    if not factory_blocks:
        return ""

    factories = "\n\n".join(factory_blocks)
    return f"""\
.pragma library

// =============================================================================
// Auto-generated by qml_client_code_generator v{__version__} — DO NOT EDIT
// Source: {service_name}.yaml
//
// Model factory functions for {service_name}.
// Call these to build typed request-body objects.
// Required fields are positional; optional fields go in the trailing opts object.
//
// Import in app code:
//   .import "qrc:/src/js/generated/models/{service_name}Models.js" as {service_name}Models
// =============================================================================

{factories}
"""


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------

def main(argv: List[str]) -> int:
    if len(argv) < 3 or len(argv) > 6:
        print(
            "Usage: qml_client_code_generator.py <service_spec.yaml> <output_dir> "
            "[<models_spec_dir>] [<enums_spec_dir>] [<models_output_dir>]"
        )
        return 1

    spec_path         = Path(argv[1])
    output_dir        = Path(argv[2])
    models_dir        = Path(argv[3]) if len(argv) > 3 else None
    models_output_dir = Path(argv[5]) if len(argv) > 5 else None

    spec = _load_yaml(spec_path)

    if spec.get("type") != "service":
        raise ValueError(f"'{spec_path.name}' must have 'type: service'")

    service_name: str = spec.get("name", "")
    if not service_name:
        raise ValueError(f"Service spec '{spec_path.name}' must include a 'name' field")

    model_specs = _load_all_model_specs(models_dir) if models_dir else None

    # Write client file (HTTP transport functions only)
    content = generate(spec, service_name, model_specs)
    output_dir.mkdir(parents=True, exist_ok=True)
    out_file = output_dir / f"{service_name}Client.js"
    tmp = out_file.with_suffix(".js.tmp")
    tmp.write_text(content, encoding="utf-8")
    tmp.replace(out_file)
    print(f"[qml_client_code_generator] Generated client: {out_file}")

    # Write models file (factory functions) if models_output_dir was given
    if models_output_dir and model_specs:
        models_content = generate_models_js(spec, service_name, model_specs)
        if models_content:
            models_output_dir.mkdir(parents=True, exist_ok=True)
            models_file = models_output_dir / f"{service_name}Models.js"
            tmp_m = models_file.with_suffix(".js.tmp")
            tmp_m.write_text(models_content, encoding="utf-8")
            tmp_m.replace(models_file)
            print(f"[qml_client_code_generator] Generated models:  {models_file}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
