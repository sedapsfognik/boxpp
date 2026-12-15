"""The service skeleton: the service class, one header per endpoint and the route
tables, from a service spec (read and checked by boxpp_codegen/spec/service.py).

    boxpp service <spec.yaml> -o <dir> [--namespace <ns>] [--list]

writes <dir>/<Spec>Base.hpp and <Spec>Base.cpp (the generated service class, the base of the one the
team writes), endpoints/<Endpoint>.hpp (one per
endpoint key: its macros) and, for every HTTP endpoint, results/<Name>Result.hpp and .cpp (what
its handler returns). `--list` prints the files, without writing them (CMake compiles the .cpp
files).
"""

import json
import re
import sys
from pathlib import Path
from typing import Callable, Dict, List, Optional, Tuple

from boxpp_codegen.common.naming import pascal
from boxpp_codegen.common.output import banner, write_file
from boxpp_codegen.spec.resources import CLIENTS, KINDS, accessor_name, load_resources
from boxpp_codegen.spec.service import (ERROR_MODEL, uses_protobuf_operation, SPEC_PATH_KEY, chron_operations, http_operations, load_service_spec, model_info, service_clients,
                                         service_settings, rmq_operations, rmq_queues, tgbot_operations, ws_operations)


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
        f'#include "generated/cpp/service/{service_name}/{base_class_name(spec)}.hpp"',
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
        f'#include "generated/cpp/service/{service_name}/{base_class_name(spec)}.hpp"',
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
        f'#include "generated/cpp/service/{service_name}/{base_class_name(spec)}.hpp"',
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
        f'#include "generated/cpp/service/{service_name}/{base_class_name(spec)}.hpp"',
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


def base_class_name(spec: Dict) -> str:
    """The generated service class: `name: DemoService` → DemoServiceBase. The team writes
    DemoService (src/DemoService.hpp), derived from it."""
    return f"{spec['name']}Base"


def generate_header(spec: Dict) -> str:
    """<Name>Base.hpp: the generated service class, the base of the one the team writes
    (`class <Name> final : public <Name>Base`, src/<Name>.hpp): the declared resources and their
    accessors, the service's own settings, the setup*Routes() that bind the handlers. onInit() and
    onShutdown() stay BaseService's pure virtuals, so only the written class can be built."""
    service_name = spec.get("name")
    if not service_name:
        raise ValueError("Service specification must include 'name'")
    base = base_class_name(spec)

    base_include = spec.get("baseInclude")
    base_include_line = f'#include "{base_include}"' if base_include else "#include <boxpp/service/http/PistacheFwd.hpp>"

    if not http_operations(spec):
        raise ValueError("No operations found in service specification")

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
    clients = service_clients(spec)
    namespace = _GENERATED_NS

    # `settings: <Model>`: the service's own settings, checked by validate() with the rest.
    own = service_settings(spec)
    settings_include = f'#include "generated/cpp/models/{own.include}.hpp"\n' if own is not None else ""
    own_getter = ""
    own_param = ""
    own_member = ""
    own_accessor = ""
    own_member_of_base = ""
    if own is not None:
        own_getter = (f"    /// The `service` section as {own.model}.\n"
                      f"    const {own.model}::CPtr& service() const noexcept;\n")
        own_param = f", {own.model}::CPtr service"
        own_member = f"    {own.model}::CPtr service_;\n"
        own_accessor = (f"  /// The settings JSON's `service` section, as the spec's {own.model}.\n"
                        f"  const {own.model}& serviceSettings() const noexcept;\n\n")
        own_member_of_base = f"  {own.model}::CPtr serviceSettings_;\n"

    # `resources: {clients: [...]}`: the services it calls, their clients built over clientTransport().
    client_declarations = ""
    client_accessors = ""
    client_members = ""
    destructor = ""
    if clients:
        client_declarations = (f"\nnamespace {namespace} {{\n"
                               + "".join(f"class {c.class_name};\n" for c in clients)
                               + f"}}  // namespace {namespace}\n")
        client_accessors = "  // resources.clients: each client, and its settings entry\n" + "".join(
            f"  {namespace}::{c.class_name}& {c.accessor}() const noexcept;\n"
            f"  const ClientSettings& {c.accessor}Settings() const noexcept;\n" for c in clients)
        client_members = "".join(f"  std::unique_ptr<{namespace}::{c.class_name}> {c.accessor}_;\n" for c in clients)
        destructor = "\n  // Defined in the .cpp, where the clients are complete.\n" \
                     f"  ~{base}() noexcept override;\n"
    private_block = ""
    if own_member_of_base or client_members:
        private_block = f"\n private:\n{own_member_of_base}{client_members}"

    return f"""{_banner(spec)}
#pragma once

{base_include_line}
#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/DeclaredResources.hpp>
#include <boxpp/types/ValueResult.hpp>
#include \"generated/cpp/settings/Settings.hpp\"
{settings_include}#include <memory>
{client_declarations}
// What the spec generates for {service_name}: its resources, settings, clients and routes. The team
// writes `class {service_name} final : public {base}` (src/{service_name}.hpp), the one entry point to
// the business logic, with onInit() and onShutdown(); main() checks the settings (validate()) and
// constructs that one from them.
class {base} : public boxpp::BaseService {{
 public:
  /// The settings JSON, checked against this spec: every resource and client it declares has its
  /// entry and nothing else does, and the `service` section is what the spec's `settings:` says.
  /// Only validate() makes one, so the service is never built from settings it can't run with.
  class ValidSettings final {{
   public:
    /// All of them.
    const Settings::CPtr& settings() const noexcept;
{own_getter}
   private:
    friend class {base};

    ValidSettings(Settings::CPtr settings{own_param}) noexcept;

    Settings::CPtr settings_;
{own_member}  }};

  /// The class the handler macros register their routes for (`ServiceType::GeneratedBase`), so a
  /// handler of the written {service_name} binds here.
  using GeneratedBase = {base};
{destructor}
  /// `settings` checked against this spec, or every problem, one per line.
  static boxpp::ValueResult<ValidSettings> validate(Settings::CPtr settings) noexcept;

  /// The resources the spec declares (`resources:`); validate() requires a settings entry for each of
  /// them, and nothing else.
  static const boxpp::DeclaredResources& declaredResources() noexcept;

{own_accessor}{accessors_block}{client_accessors}
 protected:
  explicit {base}(const ValidSettings& settings) noexcept;

{extra_setup}{private_block}}};
"""


def _resource_accessor_list(resources: Dict[str, List[str]], service_name: str) -> List[Tuple[str, str, str, str]]:
    """(kind, C++ type, accessor, getter call) of every declared resource: notesPostgres() →
    getPostgres("notes")."""
    accessors: List[Tuple[str, str, str, str]] = []
    seen: Dict[str, str] = {}
    for kind, (cpp_type, _suffix, getter) in KINDS.items():
        for name in resources[kind]:
            acc = accessor_name(name, kind)
            if acc in seen:
                raise ValueError(f"{service_name}: resources {seen[acc]} and {kind} '{name}' both make the "
                                 f"accessor {acc}() — rename one")
            seen[acc] = f"{kind} '{name}'"
            accessors.append((kind, cpp_type, acc, f'{getter}("{name}")'))
    return accessors


def _resource_accessors(resources: Dict[str, List[str]], service_name: str) -> str:
    """The accessors' declarations, one per declared resource, grouped by kind."""
    lines: List[str] = []
    last_kind = ""
    for kind, cpp_type, acc, _call in _resource_accessor_list(resources, service_name):
        if kind != last_kind:
            lines.append(f"  // resources.{kind}")
            last_kind = kind
        lines.append(f"  {cpp_type}& {acc}() const noexcept;")
    return "\n".join(lines) + ("\n" if lines else "")


def _resource_accessor_definitions(resources: Dict[str, List[str]], service_name: str, base: str) -> str:
    return "".join(f"\n{cpp_type}& {base}::{acc}() const noexcept\n{{\n  return {call};\n}}\n"
                   for _kind, cpp_type, acc, call in _resource_accessor_list(resources, service_name))


def _cpp_string_list(names: List[str]) -> str:
    return "{" + ", ".join(f'"{n}"' for n in names) + "}"


def generate_impl(spec: Dict) -> str:
    """<Name>Base.cpp: the generated service class's members."""
    service_name = spec.get("name")
    if not service_name:
        raise ValueError("Service specification must include 'name'")
    base = base_class_name(spec)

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

    declared = ",\n".join(f"      .{kind} = {_cpp_string_list(resources[kind])}" for kind in (*KINDS, CLIENTS))

    extra_setup = ""
    if resources["http"]:
        extra_setup += f"""
void {base}::setupHttpRoutes() noexcept
{{
  // Each endpoint is bound to the HTTP server its key names (`http/<server>/…`).
  for (const std::string& server : declaredResources().http) {{
    boxpp::bindHttpRoutes(*this, boxpp::registeredRoutes<{base}, boxpp::HttpRoute>(), server);
  }}
}}
"""
    if resources["rabbitmq"]:
        extra_setup += f"""
void {base}::setupRmqRoutes() noexcept
{{
  // One consumer per queue (rmq/<connection>/<queue>): declared, bound as its
  // spec says, dispatching each message by the queue's family field.
  boxpp::bindRmqRoutes(*this, boxpp::registeredRoutes<{base}, boxpp::RmqRoute>(), std::vector<boxpp::RmqQueueDef>{{
{_rmq_queue_table(spec)}
  }});
}}
"""
    if resources["websocket"]:
        extra_setup += f"""
void {base}::setupWsRoutes() noexcept
{{
  // Each handler is served on the WebSocket server its key names (`ws/<server>/…`).
  boxpp::bindWsRoutes(*this, boxpp::registeredRoutes<{base}, boxpp::WsRoute>());
}}
"""
    if resources["tgbot"]:
        extra_setup += f"""
void {base}::setupTgBotRoutes() noexcept
{{
  // Each handler belongs to the bot its key names (`tgbot/<bot>/<Model>`).
  boxpp::bindTgRoutes(*this, boxpp::registeredRoutes<{base}, boxpp::TgRoute>());
}}
"""
    if has_chron:
        extra_setup += f"""
void {base}::setupChronRoutes() noexcept
{{
  boxpp::bindChronRoutes(*this, boxpp::registeredRoutes<{base}, boxpp::ChronRoute>());
}}
"""

    own = service_settings(spec)
    clients = service_clients(spec)
    namespace = _GENERATED_NS
    if own is not None:
        extra_includes += (f'#include "generated/cpp/models/{own.include}Validator.hpp"\n'
                           '#include <boxpp/adapters/json/NlohmannJsonReader.hpp>\n')
    for client in clients:
        extra_includes += f'#include "generated/cpp/clients/{client.class_name}.hpp"\n'

    member_inits = ""
    if own is not None:
        member_inits += "\n    , serviceSettings_(settings.service())"
    for c in clients:
        member_inits += (f"\n    , {c.accessor}_(std::make_unique<{namespace}::{c.class_name}>(clientTransport(),\n"
                         f"          {namespace}::{c.class_name}::JwtProvider{{}},\n"
                         f'          getClientSettings("{c.name}")->api_key().value_or(""),\n'
                         f'          getClientSettings("{c.name}")->base_url(),\n'
                         f'          getClientSettings("{c.name}")->timeout(),\n'
                         f'          "{c.api_key_header}"))')
    destructor = f"\n{base}::~{base}() noexcept = default;\n" if clients else ""
    client_accessors = "".join(f"\n{namespace}::{c.class_name}& {base}::{c.accessor}() const noexcept\n{{\n  return *{c.accessor}_;\n}}\n"
                               f"\nconst ClientSettings& {base}::{c.accessor}Settings() const noexcept\n{{\n"
                               f'  return *getClientSettings("{c.name}");\n}}\n'
                               for c in clients)

    return f"""{_banner(spec)}
#include "generated/cpp/service/{service_name}/{base}.hpp"
#include "generated/cpp/settings/Settings.hpp"
#include "settings/BaseSettings.hpp"
#include "settings/HttpSettings.hpp"

#include <boxpp/service/RouteRegistry.hpp>
#include <optional>
#include <string>
#include <utility>
#include <vector>
{extra_includes}
{base}::ValidSettings::ValidSettings(Settings::CPtr settings{", " + own.model + "::CPtr service" if own is not None else ""}) noexcept
    : settings_(std::move(settings)){chr(10) + "    , service_(std::move(service))" if own is not None else ""}
{{
}}

const Settings::CPtr& {base}::ValidSettings::settings() const noexcept
{{
  return settings_;
}}
{_valid_settings_service(own, base)}
{base}::{base}(const ValidSettings& settings) noexcept
    : BaseService(settings.settings(), declaredResources()){member_inits}
{{
}}
{destructor}
boxpp::ValueResult<{base}::ValidSettings> {base}::validate(Settings::CPtr settings) noexcept
{{
  if (!settings)
  {{
    return {{.value = std::nullopt, .error = "no settings"}};
  }}
  std::vector<std::string> problems = boxpp::BaseService::settingsProblems(*settings, declaredResources());
{_validate_service_section(spec, own)}  if (!problems.empty())
  {{
    std::string error = "{service_name}'s settings don't match its spec:";
    for (const std::string& problem : problems)
    {{
      error += "\\n  - " + problem;
    }}
    return {{.value = std::nullopt, .error = error}};
  }}
  return {{.value = ValidSettings(std::move(settings){", std::move(service)" if own is not None else ""}), .error = std::nullopt}};
}}

const boxpp::DeclaredResources& {base}::declaredResources() noexcept
{{
  static const boxpp::DeclaredResources declared{{
{declared},
  }};
  return declared;
}}
{_service_settings_accessor(own, base)}{_resource_accessor_definitions(resources, str(service_name), base)}{client_accessors}
{extra_setup}"""


def _valid_settings_service(own, base: str) -> str:
    """ValidSettings::service() of a spec with `settings: <Model>`; nothing without."""
    if own is None:
        return ""
    return f"""
const {own.model}::CPtr& {base}::ValidSettings::service() const noexcept
{{
  return service_;
}}
"""


def _validate_service_section(spec: Dict, own) -> str:
    """validate()'s check of the `service` section: read into the model the spec names, or refused
    when it names none."""
    if own is None:
        return """  if (settings->service())
  {
    problems.push_back("a `service` section, but the service spec names no settings model (`settings: <Model>`)");
  }
"""
    model = own.model
    return f"""  {model}::CPtr service = nullptr;
  if (!settings->service())
  {{
    problems.push_back("no `service` section; {spec['name']} reads its {model} from it");
  }}
  else
  {{
    const boxpp::CreateResult<{model}> read = {model}Validator::create<boxpp::NlohmannJsonReader>(*settings->service());
    if (!read.model)
    {{
      problems.push_back("the `service` section is not a valid {model}: " + read.error.value_or("refused"));
    }}
    service = read.model;
  }}
"""


def _service_settings_accessor(own, base: str) -> str:
    """serviceSettings() of a spec with `settings: <Model>`: never null, validate() made it."""
    if own is None:
        return ""
    return f"""
const {own.model}& {base}::serviceSettings() const noexcept
{{
  return *serviceSettings_;
}}
"""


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
    return [f'  const boxpp::WriteResult<std::string> written = boxpp::serializeModel<{body_type}, {model}Validator>(body, "{mime}");',
            "  if (!written.ok() || !written.data)",
            "  {",
            f'    return internalError("{fn}: " + written.error.value_or("{model} not written"));',
            "  }",
            f'  return {cls}({status}, *written.data, "{mime}");']


def _sends_models(operation: Dict) -> bool:
    """Whether a status sends a model (then the Result has boxpp's 500 for one it can't send)."""
    return any(r["model"] and r["model"] != ERROR_MODEL and not r["none"] for r in operation.get("responses") or [])


def _result_models(spec: Dict, operation: Dict) -> List[Tuple[str, str, bool]]:
    """(model, its include path under generated/cpp/models, sent as protobuf) of every model the
    endpoint's statuses send, in order, once each."""
    models: List[Tuple[str, str, bool]] = []
    for r in operation.get("responses") or []:
        if r["model"] and r["model"] != ERROR_MODEL and not r["none"]:
            entry = (r["model"], _model_include(spec, r["model"]), r["mime"] == "application/x-protobuf")
            if entry not in models:
                models.append(entry)
    return models


def _success(operation: Dict) -> Dict:
    """The endpoint's one 2xx response."""
    return next(r for r in operation.get("responses") or [] if 200 <= r["code"] < 300)


def _outcome_type(operation: Dict) -> str:
    """The boxpp::Outcome a handler's operation returns for the endpoint's 2xx: the body model,
    a vector of it for `json::array<Model>`, void for `none`."""
    ok = _success(operation)
    if ok["none"]:
        return "boxpp::Outcome<void>"
    if ok["array"]:
        return f"boxpp::Outcome<std::vector<{ok['model']}>>"
    return f"boxpp::Outcome<{ok['model']}>"


def _failure_statuses(operation: Dict) -> List[Dict]:
    """The declared error statuses a boxpp::Failure can be answered with: each 4xx/5xx whose body
    is `json::Error` (the failure's message and code) or `none`."""
    return [r for r in operation.get("responses") or []
            if r["code"] >= 400 and (r["none"] or r["model"] == ERROR_MODEL)]


def generate_result_header(spec: Dict, operation: Dict) -> str:
    """results/<Endpoint>Result.hpp: the endpoint's `Result`, a boxpp::HttpResponse made only
    through one static constructor per status its spec declares, so a handler can't answer
    anything else; plus of(outcome) and failed(failure), which answer a boxpp::Outcome /
    boxpp::Failure with those statuses."""
    cls = result_class_name(operation)
    derived = ", ".join(str(s) for s in operation.get("derivedStatuses") or [])
    includes = ['#include <boxpp/service/http/HttpResponse.hpp>',
                '#include <boxpp/service/Outcome.hpp>',
                '#include "generated/cpp/boxpp/Failure.hpp"']
    for _model, rel, _protobuf in _result_models(spec, operation):
        includes.append(f'#include "generated/cpp/models/{rel}.hpp"')
        includes.append(f'#include "generated/cpp/models/{rel}Validator.hpp"')
    includes += ["", "#include <cstdint>", "#include <memory>", "#include <optional>", "#include <string>",
                 "#include <vector>"]
    lines = [
        _banner(spec),
        "#pragma once",
        "",
        *includes,
        "",
        f"// What {operation['method'].upper()} {operation['path']} answers: the statuses its spec declares, "
        f"one constructor each.",
        f"// boxpp adds {derived} by itself (as a JSON Error).",
        f"class {cls} : public boxpp::HttpResponse",
        "{",
        "public:",
    ]
    for r in operation.get("responses") or []:
        status, fn = r["code"], r["name"]
        if r["none"]:
            lines += [f"  // {status}: none",
                      f"  static {cls} {fn}() noexcept;"]
        elif r["model"] == ERROR_MODEL:
            lines += [f"  // {status}: json::Error",
                      f"  static {cls} {fn}(const std::string& error, const std::optional<std::string>& code = std::nullopt) noexcept;"]
        elif r["array"]:
            m = r["model"]
            lines += [f"  // {status}: json::array<{m}>",
                      f"  static {cls} {fn}(const std::vector<{m}>& body) noexcept;"]
        else:
            m, enc = r["model"], ("json" if r["mime"] == "application/json" else "protobuf")
            lines += [f"  // {status}: {enc}::{m}",
                      f"  static {cls} {fn}(const {m}& body) noexcept;",
                      f"  // A null {m} is a 500.",
                      f"  static {cls} {fn}(const std::shared_ptr<{m}>& body) noexcept;",
                      f"  // A model made by {m}Validator::create: one it refused is a 500.",
                      f"  static {cls} {fn}(const {m}Validator::CreateResult& made) noexcept;"]
    ok = _success(operation)
    declared = ", ".join(str(r["code"]) for r in _failure_statuses(operation)) or "none"
    lines += [
        "",
        f"  // The outcome of the endpoint's operation: its value as the {ok['code']}, its failure as failed() answers it.",
        f"  static {cls} of(const {_outcome_type(operation)}& outcome) noexcept;",
        "  // A failure: the status its kind answers (boxpp::failureStatus) when the spec declares it",
        f"  // (here: {declared}), with its message and code; otherwise boxpp's 500, the failure logged.",
        f"  static {cls} failed(const boxpp::Failure& failure) noexcept;",
    ]
    lines += ["", "private:", f"  {cls}(std::uint16_t status, std::string body, std::string mime) noexcept;"]
    lines += [
        "",
        "  // boxpp's 500: a handler result it can't send, or a failure whose status the spec doesn't declare.",
        "  // The client gets a generic Error: the detail (a refusal may quote field values) is only logged.",
        f"  static {cls} internalError(const std::string& detail) noexcept;",
    ]
    lines += ["};", ""]
    return "\n".join(lines)


def generate_result_impl(spec: Dict, operation: Dict) -> str:
    """results/<Endpoint>Result.cpp: the Result's constructors.

    Nothing here throws: a handler result boxpp can't send (a null model, one its validator
    refused, or one that fails to serialize) becomes boxpp's own 500, with a generic JSON Error;
    the detail is only logged."""
    service_name = spec.get("name")
    cls = result_class_name(operation)
    includes = [f'#include "generated/cpp/service/{service_name}/results/{cls}.hpp"', ""]
    for _model, rel, protobuf in _result_models(spec, operation):
        if protobuf:
            includes.append(f'#include "generated/cpp/models/{rel}.pb.h"')
    includes.append('#include <boxpp/service/http/HttpErrorJson.hpp>')
    includes.append('#include <boxpp/service/Failures.hpp>')
    if _sends_models(operation):
        includes.append('#include <boxpp/service/ModelSerialization.hpp>')
    includes += ["", "#include <spdlog/spdlog.h>", "", "#include <cstdint>", "#include <utility>"]
    lines = [
        _banner(spec),
        *includes,
        "",
        f"{cls}::{cls}(std::uint16_t status, std::string body, std::string mime) noexcept",
        "  : boxpp::HttpResponse(static_cast<Pistache::Http::Code>(status), std::move(body), std::move(mime))",
        "{",
        "}",
        "",
    ]
    lines += [
        f"{cls} {cls}::internalError(const std::string& detail) noexcept",
        "{",
        f'  spdlog::error("[http] 500 {cls}: {{}}", detail);',
        f'  return {cls}(500, boxpp::httpErrorJson("Internal server error"), "application/json");',
        "}",
        "",
    ]
    lines += _of_and_failed(cls, operation)
    for r in operation.get("responses") or []:
        status, fn = r["code"], r["name"]
        if r["none"]:
            lines += [f"{cls} {cls}::{fn}() noexcept",
                      "{",
                      f'  return {cls}({status}, "", "");',
                      "}",
                      ""]
        elif r["model"] == ERROR_MODEL:
            lines += [f"{cls} {cls}::{fn}(const std::string& error, const std::optional<std::string>& code) noexcept",
                      "{",
                      f'  return {cls}({status}, boxpp::httpErrorJson(error, code), "application/json");',
                      "}",
                      ""]
        elif r["array"]:
            m = r["model"]
            lines += [f"{cls} {cls}::{fn}(const std::vector<{m}>& body) noexcept",
                      "{",
                      *_serialized(cls, fn, f"std::vector<{m}>", m, status, r["mime"]),
                      "}",
                      ""]
        else:
            m = r["model"]
            lines += [f"{cls} {cls}::{fn}(const {m}& body) noexcept",
                      "{",
                      *_serialized(cls, fn, m, m, status, r["mime"]),
                      "}",
                      "",
                      f"{cls} {cls}::{fn}(const std::shared_ptr<{m}>& body) noexcept",
                      "{",
                      "  if (!body)",
                      "  {",
                      f'    return internalError("{fn}: no {m}");',
                      "  }",
                      f"  return {fn}(*body);",
                      "}",
                      "",
                      f"{cls} {cls}::{fn}(const {m}Validator::CreateResult& made) noexcept",
                      "{",
                      "  if (!made.model)",
                      "  {",
                      f'    return internalError("{fn}: " + made.error.value_or("no {m}"));',
                      "  }",
                      f"  return {fn}(*made.model);",
                      "}",
                      ""]
    return "\n".join(lines)


def _of_and_failed(cls: str, operation: Dict) -> List[str]:
    """Result::of(outcome) and Result::failed(failure): the 2xx with the outcome's value, or each
    declared error status whose kind the failure is (boxpp::failureStatus), else boxpp's 500."""
    ok = _success(operation)
    lines = [f"{cls} {cls}::of(const {_outcome_type(operation)}& outcome) noexcept", "{"]
    if ok["none"]:
        lines += ["  if (outcome.failure)",
                  "  {",
                  "    return failed(*outcome.failure);",
                  "  }",
                  f"  return {ok['name']}();",
                  "}",
                  ""]
    else:
        lines += ["  if (outcome.value)",
                  "  {",
                  f"    return {ok['name']}(*outcome.value);",
                  "  }",
                  "  if (outcome.failure)",
                  "  {",
                  "    return failed(*outcome.failure);",
                  "  }",
                  '  return internalError("of: an Outcome with neither a value nor a failure");',
                  "}",
                  ""]
    statuses = _failure_statuses(operation)
    lines += [f"{cls} {cls}::failed(const boxpp::Failure& failure) noexcept", "{"]
    if statuses:
        lines.append("  const std::uint16_t status = boxpp::failureStatus(failure.kind());")
    for r in statuses:
        answer = f"{r['name']}()" if r["none"] else f"{r['name']}(failure.message(), failure.code())"
        lines += [f"  if (status == {r['code']})",
                  "  {",
                  f"    return {answer};",
                  "  }"]
    lines += ['  return internalError("failed: " + boxpp::failureText(failure));',
              "}",
              ""]
    return lines


def generate_endpoint_header(spec: Dict, operation: Dict) -> str:
    """An HTTP endpoint header: the server, method and path, auth, the models."""
    service_name = spec.get("name")
    op_name = operation["name"]
    kind = operation["kind"]
    auth_type = operation.get("authType")

    includes = [
        f'#include "generated/cpp/service/{service_name}/{base_class_name(spec)}.hpp"',
        '#include <boxpp/service/http/HttpRouteMacros.hpp>',
        '#include <boxpp/service/http/HttpResponse.hpp>',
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
    includes.append('#include <boxpp/adapters/json/NlohmannJsonWriter.hpp>')
    for response in operation.get("responses") or []:
        if response["model"] and response["model"] != ERROR_MODEL:
            rel = _model_include(spec, response["model"])
            includes.append(f'#include "generated/cpp/models/{rel}.hpp"')
            includes.append(f'#include "generated/cpp/models/{rel}Validator.hpp"')
            if response["mime"] == "application/x-protobuf":
                # Protobuf only where the endpoint writes it: the message and its writer.
                includes.append(f'#include "generated/cpp/models/{rel}.pb.h"')
                includes.append('#include <boxpp/adapters/protobuf/ProtobufMessageWriter.hpp>')
    includes.append(f'#include "generated/cpp/service/{service_name}/results/{result_class_name(operation)}.hpp"')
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
    
    # The endpoint's answers: one constructor per declared status (results/<Result>.hpp)
    header_content += f"\n// What the handler returns: {result_class_name(operation)}::<status>(…)\n"
    header_content += f"#define BOXPP_ENDPOINT_{op_name}_RESULT {result_class_name(operation)}\n"

    # Whether the body is a JSON list of the body model: the handler takes it as `items`
    header_content += f"\n// The body is a JSON list (array<Model>): BOXPP_HTTP(Service, Model items)\n"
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


# C++ namespace of the project's generated protobuf messages (<ns>::service::<Message>),
# set by run(). boxpp's own specs use the default.
_GENERATED_NS = "boxpp"


def service_files(spec: Dict, spec_path: Path) -> Dict[str, "Callable[[], str]"]:
    """Every file of the service, by its path under the output folder, with what makes it."""
    stem = spec_path.stem
    files: Dict[str, Callable[[], str]] = {
        f"{stem}Base.hpp": lambda: generate_header(spec),
        f"{stem}Base.cpp": lambda: generate_impl(spec),
    }
    for operation in http_operations(spec):
        endpoint = _http_key_to_filename(operation)
        result = result_class_name(operation)
        files[f"endpoints/{endpoint}.hpp"] = lambda op=operation: generate_endpoint_header(spec, op)
        files[f"results/{result}.hpp"] = lambda op=operation: generate_result_header(spec, op)
        files[f"results/{result}.cpp"] = lambda op=operation: generate_result_impl(spec, op)
    for op in ws_operations(spec):
        files[f"endpoints/{_ws_key_to_filename(op)}.hpp"] = lambda op=op: generate_ws_endpoint_header(spec, op)
    for op in rmq_operations(spec):
        files[f"endpoints/{_rmq_key_to_filename(op)}.hpp"] = lambda op=op: generate_rmq_endpoint_header(spec, op)
    for op in chron_operations(spec):
        files[f"endpoints/{_chron_key_to_filename(op['job'])}.hpp"] = lambda op=op: generate_chron_endpoint_header(spec, op)
    for op in tgbot_operations(spec):
        files[f"endpoints/{_tgbot_key_to_filename(op)}.hpp"] = lambda op=op: generate_tgbot_endpoint_header(spec, op)
    return files


def run(spec_path: Path, out_dir: Path, namespace: str = "boxpp", list_only: bool = False) -> None:
    """The service of one spec into out_dir: <Spec>Base.hpp, <Spec>Base.cpp, endpoints/, results/;
    list_only prints the files instead of writing them."""
    global _GENERATED_NS
    _GENERATED_NS = namespace
    spec_path, out_dir = Path(spec_path), Path(out_dir)
    spec = load_service_spec(spec_path)
    files = service_files(spec, spec_path)
    for rel, make in files.items():
        if list_only:
            print(out_dir / rel)
        else:
            (out_dir / rel).parent.mkdir(parents=True, exist_ok=True)
            write_file(out_dir / rel, make())
