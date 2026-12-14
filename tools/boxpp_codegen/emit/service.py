"""The service skeleton: the service class, one header per endpoint and the route
tables, from a service spec (read and checked by boxpp_codegen/spec/service.py).

    boxpp service <spec.yaml> -o <dir> [--namespace <ns>]

writes <dir>/<Spec>.hpp, <Spec>.cpp, ProtobufBindings.hpp and endpoints/<Endpoint>.hpp.
"""

import json
import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from boxpp_codegen.common.naming import pascal
from boxpp_codegen.common.output import banner, write_file
from boxpp_codegen.spec.resources import KINDS, accessor_name, load_resources
from boxpp_codegen.spec.service import (ERROR_MODEL, uses_protobuf_operation, SPEC_PATH_KEY, chron_operations, http_operations, load_service_spec, model_info,
                                         rmq_operations, rmq_queues, tgbot_operations, ws_operations)


def _banner(spec: Dict) -> str:
    """The first line of every file generated from the service spec."""
    return banner("service", Path(spec.get(SPEC_PATH_KEY) or f"{spec['name']}.yaml").name)


def _http_key_to_filename(op: Dict) -> str:
    """Endpoint header name: http/admin/get/notes/{public_id} -> HttpAdminGetNotesPublicId."""
    return "Http" + pascal(op["server"]) + op["method"].capitalize() + pascal(op["path"])


def _ws_key_to_filename(op: Dict) -> str:
    """Endpoint header name of a message type: ws/public/GetNote -> WsPublicGetNote."""
    return "Ws" + pascal(op["server"]) + op["bodyModel"]


def _rmq_key_to_filename(op: Dict) -> str:
    """Endpoint header name: rmq/bus/demo_commands/StoreNote -> RmqDemoCommandsStoreNote."""
    return "Rmq" + pascal(op["queue"]) + op["bodyModel"]


# ---------------------------------------------------------------------------
# CHRON (scheduled job) support
# ---------------------------------------------------------------------------


def _chron_key_to_filename(job: str) -> str:
    """Convert a chron job name to a PascalCase filename prefix.

    Examples:
      factor_percent_refresh -> ChronFactorPercentRefresh
      cache.warmup         -> ChronCacheWarmup
    """
    return "Chron" + pascal(job)


def generate_ws_endpoint_header(spec: Dict, op: Dict) -> str:
    """Generate WS endpoint header."""
    service_name = spec.get("name")
    op_id = op["name"]
    path = op["path"]
    body_model = op.get("bodyModel")
    response_model = op.get("responseModel")

    lines = [
        _banner(spec),
        "#pragma once",
        "",
        f"// Spec: {op['key']} — message type {op['typeId']} on WebSocket server '{op['server']}' ({path})",
        "",
        f'#include "generated/cpp/service/{service_name}/{service_name}.hpp"',
        '#include <boxpp/service/ws/WsRouteMacros.hpp>',
        '#include <boxpp/service/ws/WsResult.hpp>',
    ]
    if body_model:
        lines.append(f'#include "generated/cpp/models/requests/{body_model}.hpp"')
        lines.append(f'#include "generated/cpp/models/requests/{body_model}Validator.hpp"')
    if response_model:
        lines.append(f'#include "generated/cpp/models/{response_model}.hpp"')
        lines.append(f'#include "generated/cpp/models/{response_model}Validator.hpp"')
    lines.append('#include <boxpp/adapters/json/NlohmannJsonWriter.hpp>')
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
        _banner(spec),
        "#pragma once",
        "",
        f"// Spec: {op['key']} — the {body_model} message on queue '{op['queue']}' (connection '{op['connection']}')",
        "",
        f'#include "generated/cpp/service/{service_name}/{service_name}.hpp"',
        '#include <boxpp/service/rmq/RmqRouteMacros.hpp>',
        '#include <boxpp/service/rmq/RmqResult.hpp>',
        f'#include "generated/cpp/models/{op["include"]}.hpp"',
        f'#include "generated/cpp/models/{op["include"]}Validator.hpp"',
    ]
    if response_model:
        lines.append(f'#include "generated/cpp/models/{op["responseInclude"]}.hpp"')
        lines.append(f'#include "generated/cpp/models/{op["responseInclude"]}Validator.hpp"')
    lines += [
        '#include <boxpp/adapters/json/NlohmannJsonWriter.hpp>',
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
    """The queues for boxpp::bindRmqRoutes (RmqRouteBinding.hpp): connection, queue, field, bindings."""
    queues = rmq_queues(spec)
    rmq_operations(spec, queues=queues)  # fills each queue's messages and field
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
        _banner(spec),
        "#pragma once",
        "",
        f"// Spec: chron/{job}",
        f"// Schedule: {schedule_comment}"
        + (", runOnStart" if op.get("runOnStart") else ""),
        "",
        f'#include "generated/cpp/service/{service_name}/{service_name}.hpp"',
        '#include <boxpp/service/chron/ChronRouteMacros.hpp>',
        '#include <boxpp/service/chron/ChronResult.hpp>',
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


def _tgbot_key_to_filename(op: Dict) -> str:
    """Endpoint header name: tgbot/main/Echo -> TgMainEcho, tgbot/main/text -> TgMainText."""
    return "Tg" + pascal(op["bot"]) + (op["model"] if op["kind"] == "command" else "Text")


def _cpp_str(text: str) -> str:
    return json.dumps(text, ensure_ascii=False)


def generate_tgbot_endpoint_header(spec: Dict, op: Dict) -> str:
    """A Telegram endpoint header: the bot, the command and its menu text, the usage."""
    service_name = spec.get("name")
    op_id = op["name"]
    includes = [
        f'#include "generated/cpp/service/{service_name}/{service_name}.hpp"',
        '#include <boxpp/service/telegram/TgRouteMacros.hpp>',
    ]
    # The macro parses the text into <Model> via <Model>Validator, outside the handler body.
    if op["model"]:
        includes.append(f'#include "generated/cpp/models/{op["include"]}.hpp"')
        includes.append(f'#include "generated/cpp/models/{op["include"]}Validator.hpp"')
    what = (f"/{op['command']} — the {op['model']} message" if op["kind"] == "command"
            else "plain text (not a command)" + (f", parsed into {op['model']}" if op["model"] else ""))
    label = f"{op['bot']}/{op['model'] if op['kind'] == 'command' else 'text'}"
    lines = [
        _banner(spec),
        "#pragma once",
        "",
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
    base_include_line = f'#include "{base_include}"' if base_include else "#include <boxpp/service/http/PistacheFwd.hpp>"
    base_class = spec.get("baseClass", "HttpServiceBase")
    
    operations = http_operations(spec)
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
            extra_setup += f"  void {hook}() noexcept override;\n"
    if has_chron:
        extra_setup += "  void setupChronRoutes() noexcept override;\n"

    accessors_block = _resource_accessors(resources, str(service_name))

    return f"""{_banner(spec)}
#pragma once

{base_include_line}
#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/DeclaredResources.hpp>
#include \"generated/cpp/settings/Settings.hpp\"
#include <memory>

{forward_decls}class {service_name} : public boxpp::BaseService {{
 public:
  explicit {service_name}(Settings::CPtr settings) noexcept;

  /// The resources the spec declares (`resources:`); BaseService::start()
  /// requires a settings entry for each of them, and nothing else.
  static const boxpp::DeclaredResources& declaredResources() noexcept;

{accessors_block}
{extra_setup}
{methods_block}

 protected:
  bool onInit() noexcept override;
  void onShutdown() noexcept override;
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
            lines.append(f'  {cpp_type}& {acc}() const noexcept {{ return {getter}("{name}"); }}')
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

    # Each setup*Routes() binds the routes its service's handler files registered
    # (boxpp::registeredRoutes, RouteRegistry.hpp).
    extra_includes = ""
    if resources["http"]:
        extra_includes += '#include <boxpp/service/http/HttpRouteBinding.hpp>\n'
    if resources["rabbitmq"]:
        extra_includes += '#include <boxpp/service/rmq/RmqRouteBinding.hpp>\n'
    if resources["websocket"]:
        extra_includes += '#include <boxpp/service/ws/WsRouteBinding.hpp>\n'
    if has_chron:
        extra_includes += '#include <boxpp/service/chron/ChronRouteBinding.hpp>\n'
    if resources["tgbot"]:
        extra_includes += '#include <boxpp/service/telegram/TgRouteBinding.hpp>\n'

    declared = ",\n".join(f"      .{kind} = {_cpp_string_list(resources[kind])}" for kind in KINDS)

    extra_setup = ""
    if resources["http"]:
        extra_setup += f"""
void {service_name}::setupHttpRoutes() noexcept {{
  // Each endpoint is bound to the HTTP server its key names (`http/<server>/…`).
  for (const std::string& server : declaredResources().http) {{
    boxpp::bindHttpRoutes(*this, boxpp::registeredRoutes<{service_name}, boxpp::HttpRoute>(), server);
  }}
}}
"""
    if resources["rabbitmq"]:
        extra_setup += f"""
void {service_name}::setupRmqRoutes() noexcept {{
  // One consumer per queue (rmq/<connection>/<queue>): declared, bound as its
  // spec says, dispatching each message by the queue's family field.
  boxpp::bindRmqRoutes(*this, boxpp::registeredRoutes<{service_name}, boxpp::RmqRoute>(), std::vector<boxpp::RmqQueueDef>{{
{_rmq_queue_table(spec)}
  }});
}}
"""
    if resources["websocket"]:
        extra_setup += f"""
void {service_name}::setupWsRoutes() noexcept {{
  // Each handler is served on the WebSocket server its key names (`ws/<server>/…`).
  boxpp::bindWsRoutes(*this, boxpp::registeredRoutes<{service_name}, boxpp::WsRoute>());
}}
"""
    if resources["tgbot"]:
        extra_setup += f"""
void {service_name}::setupTgBotRoutes() noexcept {{
  // Each handler belongs to the bot its key names (`tgbot/<bot>/<Model>`).
  boxpp::bindTgRoutes(*this, boxpp::registeredRoutes<{service_name}, boxpp::TgRoute>());
}}
"""
    if has_chron:
        extra_setup += f"""
void {service_name}::setupChronRoutes() noexcept {{
  boxpp::bindChronRoutes(*this, boxpp::registeredRoutes<{service_name}, boxpp::ChronRoute>());
}}
"""

    return f"""{_banner(spec)}
#include "generated/cpp/service/{service_name}/{service_name}.hpp"
#include "generated/cpp/settings/Settings.hpp"
#include "settings/BaseSettings.hpp"
#include "settings/HttpSettings.hpp"

#include <boxpp/service/RouteRegistry.hpp>
#include <string>
#include <vector>
{extra_includes}
{service_name}::{service_name}(Settings::CPtr settings) noexcept
    : BaseService(std::move(settings), declaredResources()) {{}}

const boxpp::DeclaredResources& {service_name}::declaredResources() noexcept {{
  static const boxpp::DeclaredResources declared{{
{declared},
  }};
  return declared;
}}

{extra_setup}"""


def _model_include(spec: Dict, model: str, fallback_dir: str = "") -> str:
    """generated/cpp/models/<…>: where the model's spec is under models/ (or the old guess without a spec path)."""
    info = model_info(spec, model)
    if info is not None:
        return info.include
    return f"{fallback_dir}/{model}" if fallback_dir else model


def result_class_name(operation: Dict) -> str:
    """handleHttpAdminGetNotes -> HttpAdminGetNotesResult."""
    name = operation["name"]
    return (name[len("handle"):] if name.startswith("handle") else name[0].upper() + name[1:]) + "Result"


def _serialized(cls: str, fn: str, body_type: str, model: str, status, mime: str) -> List[str]:
    """A Result constructor's body: `body` written as `mime`, or boxpp's 500 when it can't be."""
    return [f'    const auto written = boxpp::serializeModel<{body_type}, {model}Validator>(body, "{mime}");',
            "    if (!written.ok() || !written.data)",
            "    {",
            f'      return unsendable("{fn}: " + written.error.value_or("{model} not written"));',
            "    }",
            f'    return {cls}({status}, *written.data, "{mime}");']


def generate_result_class(operation: Dict) -> str:
    """The endpoint's `Result`: a boxpp::HttpResponse made only through one static constructor per
    status its spec declares, so a handler can't answer anything else.

    Nothing here throws: a handler result boxpp can't send (a null model, one its validator
    refused, or one that fails to serialize) becomes boxpp's own 500, with a generic JSON Error;
    the detail is only logged."""
    cls = result_class_name(operation)
    derived = ", ".join(str(s) for s in operation.get("derivedStatuses") or [])
    lines = [
        f"// What {operation['method'].upper()} {operation['path']} answers: the statuses its spec declares, "
        f"one constructor each.",
        f"// boxpp adds {derived} by itself (as a JSON Error).",
        f"class {cls} : public boxpp::HttpResponse",
        "{",
        f"  {cls}(int status, std::string body, std::string mime) noexcept",
        "    : boxpp::HttpResponse(static_cast<Pistache::Http::Code>(status), std::move(body), std::move(mime))",
        "  {",
        "  }",
        "",
    ]
    responses = operation.get("responses") or []
    if any(r["model"] and r["model"] != ERROR_MODEL and not r["none"] for r in responses):
        lines += [
            "  // boxpp's 500 for a handler result it can't send. The client gets a generic Error: the detail",
            "  // (a refusal may quote field values) is only logged.",
            f"  static {cls} unsendable(const std::string& detail) noexcept",
            "  {",
            f'    spdlog::error("[http] 500 {cls}: {{}}", detail);',
            f'    return {cls}(500, boxpp::httpErrorJson("Internal server error"), "application/json");',
            "  }",
            "",
        ]
    lines.append("public:")
    for r in responses:
        status, fn = r["code"], r["name"]
        if r["none"]:
            lines += [f"  // {status}: none",
                      f"  static {cls} {fn}() noexcept",
                      "  {",
                      f'    return {cls}({status}, "", "");',
                      "  }"]
        elif r["model"] == ERROR_MODEL:
            lines += [f"  // {status}: json::Error",
                      f"  static {cls} {fn}(const std::string& error, const std::optional<std::string>& code = std::nullopt) noexcept",
                      "  {",
                      f'    return {cls}({status}, boxpp::httpErrorJson(error, code), "application/json");',
                      "  }"]
        elif r["array"]:
            m = r["model"]
            lines += [f"  // {status}: json::array<{m}>",
                      f"  static {cls} {fn}(const std::vector<{m}>& body) noexcept",
                      "  {",
                      *_serialized(cls, fn, f"std::vector<{m}>", m, status, r["mime"]),
                      "  }"]
        else:
            m, enc = r["model"], ("json" if r["mime"] == "application/json" else "protobuf")
            lines += [f"  // {status}: {enc}::{m}",
                      f"  static {cls} {fn}(const {m}& body) noexcept",
                      "  {",
                      *_serialized(cls, fn, m, m, status, r["mime"]),
                      "  }",
                      f"  // A null {m} is a 500.",
                      f"  static {cls} {fn}(const std::shared_ptr<{m}>& body) noexcept",
                      "  {",
                      "    if (!body)",
                      "    {",
                      f'      return unsendable("{fn}: no {m}");',
                      "    }",
                      f"    return {fn}(*body);",
                      "  }",
                      f"  // A model made by {m}Validator::create: one it refused is a 500.",
                      f"  static {cls} {fn}(const {m}Validator::CreateResult& made) noexcept",
                      "  {",
                      "    if (!made.model)",
                      "    {",
                      f'      return unsendable("{fn}: " + made.error.value_or("no {m}"));',
                      "    }",
                      f"    return {fn}(*made.model);",
                      "  }"]
    lines += ["};", ""]
    return "\n".join(lines) + "\n"


def generate_endpoint_header(spec: Dict, operation: Dict) -> str:
    """An HTTP endpoint header: the server, method and path, auth, the models."""
    service_name = spec.get("name")
    op_name = operation["name"]
    kind = operation["kind"]
    auth_type = operation.get("authType")

    includes = [
        f'#include "generated/cpp/service/{service_name}/{service_name}.hpp"',
        '#include <boxpp/service/http/HttpRouteMacros.hpp>',
        '#include <boxpp/service/http/HttpResponse.hpp>',
        '#include <boxpp/service/http/HttpErrorJson.hpp>',
        '#include <boxpp/service/ModelSerialization.hpp>',
        '#include <boxpp/adapters/http/PistacheHeaderReader.hpp>',
        '#include <boxpp/adapters/http/UrlParamsReader.hpp>',
        '#include <boxpp/adapters/http/PistacheFormDataReader.hpp>',
    ]
    if auth_type:
        includes.append('#include "settings/BaseSettings.hpp"')
    if auth_type == "jwt":
        includes.append('#include <boxpp/service/http/JwtAuthorization.hpp>')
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
                includes.append('#include <boxpp/service/http/HttpProtobufBody.hpp>')
    if uses_protobuf_operation(operation):
        # Protobuf only where the endpoint reads or writes it: the bindings bring
        # <google/protobuf/message.h> and the messages' .pb.h.
        includes.append('#include "generated/cpp/service/ProtobufBindings.hpp"')
    includes.append('#include <boxpp/adapters/json/NlohmannJsonWriter.hpp>')
    for response in operation.get("responses") or []:
        if response["model"] and response["model"] != ERROR_MODEL:
            rel = _model_include(spec, response["model"])
            includes.append(f'#include "generated/cpp/models/{rel}.hpp"')
            includes.append(f'#include "generated/cpp/models/{rel}Validator.hpp"')
    includes += ["#include <memory>", "#include <optional>", "#include <string>", "#include <vector>",
                 "#include <spdlog/spdlog.h>"]

    # Remove duplicates while preserving order
    seen = set()
    unique_includes = []
    for inc in includes:
        if inc not in seen:
            seen.add(inc)
            unique_includes.append(inc)
    
    header_content = f"{_banner(spec)}\n#pragma once\n\n" + "\n".join(unique_includes) + "\n"
    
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
    
    # The endpoint's answers: one constructor per declared status
    header_content += "\n" + generate_result_class(operation)
    header_content += f"#define BOXPP_ENDPOINT_{op_name}_RESULT {result_class_name(operation)}\n"

    # Whether the body is a JSON list of the body model: the handler takes it as `items`
    header_content += f"\n// The body is a JSON list (array<Model>): BOXPP_HTTP(Service, Model, items)\n"
    header_content += f"#define BOXPP_ENDPOINT_{op_name}_REQUEST_ARRAY {'true' if operation.get('bodyArray') else 'false'}\n"
    
    # Add request content type from consumes specification
    consumes = operation.get("consumes", "application/json")
    header_content += f"\n// Request content type from consumes specification\n"
    header_content += f'#define BOXPP_ENDPOINT_{op_name}_REQUEST_MIME "{consumes}"\n'
    
    # How BOXPP_HTTP reads a `body`: the function, given the handler's model
    body_model = operation.get("bodyModel")
    if consumes == "application/x-protobuf" and body_model:
        header_content += f"\n// The body is read as the protobuf message, then validated as the model\n"
        header_content += (f"#define BOXPP_ENDPOINT_{op_name}_PARSE_BODY(Model) "
                           f"boxpp::parseProtobufBody<Model, Model##Validator, {_GENERATED_NS}::service::{body_model}>\n")
    else:
        header_content += f"\n// The body is read as JSON\n"
        header_content += f"#define BOXPP_ENDPOINT_{op_name}_PARSE_BODY(Model) boxpp::parseJsonBody<Model, Model##Validator>\n"

    # Add path model type if endpoint uses path parameters
    path_model = operation.get("pathModel")
    if path_model:
        header_content += f"\n// Path parameters model for this endpoint\n"
        header_content += f"#define BOXPP_ENDPOINT_{op_name}_PATH_MODEL {path_model}\n"
        header_content += f"#define BOXPP_ENDPOINT_{op_name}_PATH_VALIDATOR {path_model}Validator\n"
    
    return header_content


def generate_protobuf_bindings(spec: Dict, operations: List[Dict[str, str]]) -> str:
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
    lines.append(f"{_banner(spec)}\n#pragma once")
    lines.append("")
    lines.append("#include <string>")
    lines.append("#include <boxpp/adapters/ModelWriterBinding.hpp>")
    lines.append("#include <boxpp/adapters/protobuf/ProtobufMessageWriter.hpp>")
    lines.append("#include <boxpp/Fatal.hpp>")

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
        lines.append(f"  static std::string write(const {model_type}& model) noexcept {{")
        lines.append(f"    const auto writeResult = {validator_type}::write<std::string>(model, \"application/x-protobuf\");")
        lines.append(f"    if (!writeResult.data.has_value()) {{")
        lines.append(f"      // A valid model always writes: no protobuf writer, or a message unlike the model, is a bug.")
        lines.append(f"      boxpp::fatal(\"{model_name}: no protobuf writer for a valid model\");")
        lines.append(f"    }}")
        lines.append(f"    return *writeResult.data;")
        lines.append(f"  }}")
        lines.append(f"}};")

    lines.append("")
    lines.append("}  // namespace boxpp")
    lines.append("")

    return "\n".join(lines)


# C++ namespace of the project's generated protobuf messages (<ns>::service::<Message>),
# set by run(). boxpp's own specs use the default.
_GENERATED_NS = "boxpp"


def run(spec_path: Path, out_dir: Path, namespace: str = "boxpp") -> None:
    """The service of one spec into out_dir: <Spec>.hpp, <Spec>.cpp, ProtobufBindings.hpp, endpoints/."""
    global _GENERATED_NS
    _GENERATED_NS = namespace
    spec_path, out_dir = Path(spec_path), Path(out_dir)
    spec = load_service_spec(spec_path)
    endpoints_dir = out_dir / "endpoints"
    endpoints_dir.mkdir(parents=True, exist_ok=True)
    write_file(out_dir / f"{spec_path.stem}.hpp", generate_header(spec))
    write_file(out_dir / f"{spec_path.stem}.cpp", generate_impl(spec))

    operations = http_operations(spec)

    # Generate ProtobufBindings.hpp next to the service interface.
    protobuf_bindings_path = out_dir / "ProtobufBindings.hpp"
    write_file(protobuf_bindings_path, generate_protobuf_bindings(spec, operations))

    for operation in operations:
        endpoint_name = _http_key_to_filename(operation)
        endpoint_header = generate_endpoint_header(spec, operation)
        endpoint_path = endpoints_dir / f"{endpoint_name}.hpp"
        write_file(endpoint_path, endpoint_header)

    # Generate WS endpoint headers
    for ws_op in ws_operations(spec):
        ws_filename = _ws_key_to_filename(ws_op) + ".hpp"
        ws_header = generate_ws_endpoint_header(spec, ws_op)
        ws_path = endpoints_dir / ws_filename
        write_file(ws_path, ws_header)

    # Generate RMQ endpoint headers
    for rmq_op in rmq_operations(spec):
        rmq_filename = _rmq_key_to_filename(rmq_op) + ".hpp"
        rmq_header = generate_rmq_endpoint_header(spec, rmq_op)
        rmq_path = endpoints_dir / rmq_filename
        write_file(rmq_path, rmq_header)

    # Generate CHRON (scheduled job) endpoint headers
    for chron_op in chron_operations(spec):
        chron_filename = _chron_key_to_filename(chron_op["job"]) + ".hpp"
        chron_header = generate_chron_endpoint_header(spec, chron_op)
        chron_path = endpoints_dir / chron_filename
        write_file(chron_path, chron_header)

    # Generate Telegram bot endpoint headers (commands + message)
    for tg_op in tgbot_operations(spec):
        tg_filename = _tgbot_key_to_filename(tg_op) + ".hpp"
        tg_header = generate_tgbot_endpoint_header(spec, tg_op)
        tg_path = endpoints_dir / tg_filename
        write_file(tg_path, tg_header)
