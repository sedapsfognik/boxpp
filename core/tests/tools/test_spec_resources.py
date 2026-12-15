#!/usr/bin/env python3

"""Tests for tools/boxpp_codegen/spec/resources.py and the resources part of the service generator.

    python3 -m unittest core/tests/tools/test_spec_resources.py
"""

import os
import sys
import tempfile
import textwrap
import re
import unittest
from pathlib import Path

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "..", "tools"))

from boxpp_codegen.spec.resources import ResourceSpecError, accessor_name, load_resources, resolve  # noqa: E402
from boxpp_codegen.emit import service as gen  # noqa: E402
from boxpp_codegen.spec import service as svc  # noqa: E402


def _spec(resources=None, **endpoints):
    spec = {"name": "OrdersService", "type": "service"}
    if resources is not None:
        spec["resources"] = resources
    spec.update(endpoints)
    return spec


_HEALTH = {"operationId": "handleHealth", "responses": {200: "json::HealthResponse"}}


class TestLoadResources(unittest.TestCase):
    def test_every_kind_is_present(self):
        res = load_resources(_spec({"postgres": ["orders"], "redis": ["cache", "sessions"]}))
        self.assertEqual(res["postgres"], ["orders"])
        self.assertEqual(res["redis"], ["cache", "sessions"])
        self.assertEqual(res["http"], [])
        self.assertEqual(set(res), {"http", "mysql", "postgres", "redis", "rabbitmq", "websocket", "tgbot"})

    def test_no_block_declares_nothing(self):
        self.assertTrue(all(not names for names in load_resources(_spec()).values()))

    def test_unknown_kind(self):
        with self.assertRaisesRegex(ResourceSpecError, "unknown resource kind 'db'"):
            load_resources(_spec({"db": ["main"]}))

    def test_names_must_be_snake_case(self):
        for bad in ["Main", "1st", "my-cache", ""]:
            with self.assertRaisesRegex(ResourceSpecError, "lower_snake_case"):
                load_resources(_spec({"redis": [bad]}))

    def test_duplicate_name(self):
        with self.assertRaisesRegex(ResourceSpecError, "twice"):
            load_resources(_spec({"redis": ["cache", "cache"]}))

    def test_list_required(self):
        with self.assertRaisesRegex(ResourceSpecError, "non-empty list"):
            load_resources(_spec({"redis": "cache"}))
        with self.assertRaisesRegex(ResourceSpecError, "non-empty list"):
            load_resources(_spec({"redis": []}))

    def test_same_name_in_two_kinds_is_fine(self):
        res = load_resources(_spec({"http": ["public"], "websocket": ["public"]}))
        self.assertEqual(res["http"], res["websocket"])


class TestResolve(unittest.TestCase):
    def setUp(self):
        self.res = load_resources(_spec({"http": ["public", "admin"], "rabbitmq": ["bus"]}))

    def test_the_name_is_required_even_for_the_only_one(self):
        with self.assertRaisesRegex(ResourceSpecError, "say which rabbitmq resource .*`connection:`"):
            resolve(self.res, "rabbitmq", None, "connection", "rmq/bus/q")

    def test_named(self):
        self.assertEqual(resolve(self.res, "http", "admin", "server", "http/admin/get/x"), "admin")

    def test_several_need_a_name(self):
        with self.assertRaisesRegex(ResourceSpecError, "say which http resource .*`server:`"):
            resolve(self.res, "http", None, "server", "http/admin/get/x")

    def test_unknown_name(self):
        with self.assertRaisesRegex(ResourceSpecError, "'internal' is not a declared http resource"):
            resolve(self.res, "http", "internal", "server", "http/admin/get/x")

    def test_kind_not_declared(self):
        with self.assertRaisesRegex(ResourceSpecError, "needs a tgbot resource"):
            resolve(self.res, "tgbot", None, "bot", "tgbot/command/start")


class TestAccessorName(unittest.TestCase):
    def test_names(self):
        self.assertEqual(accessor_name("cache", "redis"), "cacheRedis")
        self.assertEqual(accessor_name("user_cache", "redis"), "userCacheRedis")
        self.assertEqual(accessor_name("orders", "postgres"), "ordersPostgres")
        self.assertEqual(accessor_name("public", "websocket"), "publicWs")
        self.assertEqual(accessor_name("main", "tgbot"), "mainTgBot")
        self.assertEqual(accessor_name("bus", "rabbitmq"), "busRmq")
        self.assertEqual(accessor_name("admin", "http"), "adminHttp")


class TestGeneratedService(unittest.TestCase):
    SPEC = _spec(
        {"http": ["public", "admin"], "postgres": ["orders"], "redis": ["cache"],
         "rabbitmq": ["bus", "partners"], "websocket": ["live"], "tgbot": ["support"]},
        **{
            "http/public/get/health": _HEALTH,
            "http/admin/get/orders/{id}": {"operationId": "handleOrders", "query": "OrderCreated",
                                        "responses": {200: "json::OrderCreated"}},
            "ws/live/OrderUpdate": {"operationId": "handleLive",
                                    "response": "json::OrderAck"},
            "rmq/bus/orders_queue": {"bindings": [{"exchange": "orders", "routingKey": "orders.created"}]},
            "rmq/bus/orders_queue/OrderCreated": {
                "operationId": "handleCreated",
                "response": {"connection": "partners", "exchange": "p", "routingKey": "k",
                             "body": "json::OrderAck"}},
            "tgbot/support/Hello": {"operationId": "handleStart"},
        })

    @classmethod
    def setUpClass(cls):
        cls.models = _Models({"LiveMessage.yaml": _family("LiveMessage"),
                              "OrderUpdate.yaml": _message("OrderUpdate", "LiveMessage", 7),
                              "SupportCommand.yaml": _commands("SupportCommand"),
                              "Hello.yaml": _command("Hello", "SupportCommand", "start"),
                              "OrderCreated.yaml": "name: OrderCreated\ntype: object\nproperties:\n  id:\n    type: u64\n",
                              "OrderAck.yaml": "name: OrderAck\ntype: object\nproperties:\n  id:\n    type: u64\n"})
        cls.SPEC = cls.models.attach(dict(cls.SPEC))

    @classmethod
    def tearDownClass(cls):
        cls.models.close()

    def test_declared_resources(self):
        impl = gen.generate_impl(self.SPEC)
        self.assertIn('.http = {"public", "admin"}', impl)
        self.assertIn('.postgres = {"orders"}', impl)
        self.assertIn('.mysql = {}', impl)
        self.assertIn('.rabbitmq = {"bus", "partners"}', impl)
        self.assertIn("BaseService(settings.settings(), declaredResources())", impl)

    def test_typed_accessors(self):
        header = gen.generate_header(self.SPEC)
        impl = gen.generate_impl(self.SPEC)
        for cpp_type, accessor, call in (("boxpp::PostgresClient", "ordersPostgres", 'getPostgres("orders")'),
                                         ("boxpp::RmqClient", "partnersRmq", 'getRmq("partners")'),
                                         ("::HttpServiceBase", "adminHttp", 'getHttpServer("admin")'),
                                         ("boxpp::TgBotClient", "supportTgBot", 'getTgBot("support")'),
                                         ("boxpp::RedisClient", "cacheRedis", 'getRedis("cache")')):
            self.assertIn(f"  {cpp_type}& {accessor}() const noexcept;\n", header)
            self.assertIn(f"{cpp_type}& OrdersServiceBase::{accessor}() const noexcept\n{{\n  return {call};\n}}\n", impl)
        self.assertNotIn("#ifdef", header)
        self.assertNotIn("return", header)   # the class, declared

    def test_route_setup_only_for_declared_kinds(self):
        header = gen.generate_header(_spec({"http": ["main"]}, **{"http/main/get/health": _HEALTH}))
        self.assertIn("setupHttpRoutes() noexcept override", header)
        self.assertNotIn("setupRmqRoutes", header)
        self.assertNotIn("setupTgBotRoutes", header)

    def test_http_servers(self):
        ops = {op["name"]: op for op in svc.http_operations(self.SPEC)}
        self.assertEqual(ops["handleHealth"]["server"], "public")
        self.assertEqual(ops["handleOrders"]["server"], "admin")
        header = gen.generate_endpoint_header(self.SPEC, ops["handleOrders"])
        self.assertIn('#define BOXPP_ENDPOINT_handleOrders_SERVER "admin"', header)
        self.assertIn("#define BOXPP_ENDPOINT_handleOrders_METHOD Pistache::Http::Method::Get", header)
        self.assertIn('#define BOXPP_ENDPOINT_handleOrders_ROUTE "/orders/:id"', header)
        self.assertIn('#define BOXPP_ENDPOINT_handleOrders_PATTERN "/orders/{id}"', header)
        self.assertIn('#include "generated/cpp/models/OrderCreatedValidator.hpp"', header)
        self.assertEqual(gen._http_key_to_filename(ops["handleOrders"]), "HttpAdminGetOrdersId")

    def test_auth_uses_the_endpoints_server(self):
        spec = _spec({"http": ["admin"]}, **{"http/admin/get/x": {
            "operationId": "handleX", "auth": "key(header x-api-key)",
            "responses": {200: "json::HealthResponse"}}})
        op = svc.http_operations(spec)[0]
        header = gen.generate_endpoint_header(spec, op)
        self.assertIn("// auth: key(header x-api-key)", header)
        self.assertIn("BOXPP_AUTH_KEY(req, res, service->getHttpSettings(BOXPP_ENDPOINT_handleX_SERVER), "
                      'boxpp::headerCredential(req, "x-api-key"))', header)

    def test_rmq_connections(self):
        op = svc.rmq_operations(self.SPEC)[0]
        header = gen.generate_rmq_endpoint_header(self.SPEC, op)
        self.assertIn('#define BOXPP_ENDPOINT_handleCreated_CONNECTION "bus"', header)
        self.assertIn('#define BOXPP_ENDPOINT_handleCreated_RESPONSE_CONNECTION "partners"', header)

    def test_rmq_response_defaults_to_the_consuming_connection(self):
        spec = _spec({"rabbitmq": ["bus"]}, **{
            "rmq/bus/q": {"bindings": [{"exchange": "x", "routingKey": "k"}]},
            "rmq/bus/q/OrderCreated": {"response": {"exchange": "e", "routingKey": "r", "body": "json::OrderAck"}}})
        op = svc.rmq_operations(spec, {})[0]
        self.assertEqual((op["connection"], op["responseConnection"]), ("bus", "bus"))

    def test_ws_and_tgbot(self):
        ws = svc.ws_operations(self.SPEC)[0]
        header = gen.generate_ws_endpoint_header(self.SPEC, ws)
        self.assertIn('#define BOXPP_WS_ENDPOINT_handleLive_SERVER "live"', header)
        self.assertIn('#define BOXPP_WS_ENDPOINT_handleLive_PATH "/live"', header)
        self.assertIn("#define BOXPP_WS_ENDPOINT_handleLive_TYPE_ID 7", header)
        self.assertIn("`type_id: const 7` in the OrderUpdate spec (LiveMessage family)", header)
        tg = svc.tgbot_operations(self.SPEC)[0]
        tg_header = gen.generate_tgbot_endpoint_header(self.SPEC, tg)
        self.assertIn('#define BOXPP_TG_ENDPOINT_handleStart_BOT "support"', tg_header)
        self.assertIn('#define BOXPP_TG_ENDPOINT_handleStart_COMMAND "start"', tg_header)
        self.assertIn('#define BOXPP_TG_ENDPOINT_handleStart_DESCRIPTION "Hello"', tg_header)
        self.assertIn('#include "generated/cpp/models/HelloValidator.hpp"', tg_header)

    def test_endpoint_without_its_kind_declared(self):
        with self.assertRaisesRegex(ResourceSpecError, "not a declared http resource"):
            svc.http_operations(_spec({"redis": ["cache"]}, **{"http/main/get/health": _HEALTH}))

    def test_http_rules(self):
        main = {"http": ["main", "admin"]}
        for keys, message in [
            ({"http/get/health": _HEALTH}, "keys are gone"),
            ({"http/main/fetch/health": _HEALTH}, "not an HTTP method"),
            ({"http/main": _HEALTH}, "`http/<server>/<method>/<path>`"),
            ({"http/main/get/health": dict(_HEALTH, server="main")}, "`server:` belongs in the key"),
            ({"http/main/get/orders/{id}": _HEALTH}, "need a `query:` model"),
            ({"http/main/get/echo": dict(_HEALTH, body="json::Echo")},
             "a GET has no body"),
            ({"http/main/delete/orders": dict(_HEALTH, body="multipart::Files")},
             "a DELETE has no body"),
            ({"http/nope/get/health": _HEALTH}, "not a declared http resource"),
        ]:
            with self.assertRaisesRegex(ValueError, message):
                svc.http_operations(_spec(main, **keys))
        with self.assertRaisesRegex(ValueError, "can't be named 'get'"):
            svc.http_operations(_spec({"http": ["get"]}, **{"http/get/get/x": _HEALTH}))
        with self.assertRaisesRegex(ValueError, "`paths:` is no longer read"):
            svc.http_operations(_spec(main, paths={}))

    def test_http_models_only_in_media_type_keys(self):
        main = {"http": ["main"]}
        legacy_response = [
            {"200": {"schema": {"$ref": "Health"}}},
            {"200": {"type": "Health"}},
            {"200": {"$ref": "Health"}},
            {"400": {"schema": {"$ref": "Error"}}},
        ]
        for responses in legacy_response:
            with self.assertRaisesRegex(ValueError, r"is `\d+: <encoding>::<Model>` or `\d+: none`, not a mapping"):
                svc.http_operations(_spec(main, **{"http/main/get/health": {"responses": responses}}))
        for param in ({"application/json": "Order"}, {"query": "OrderRef"}, {"header": "X-Request-Id"}):
            with self.assertRaisesRegex(ValueError, "`parameters:` is gone — an HTTP endpoint takes `headers:"):
                svc.http_operations(_spec(main, **{"http/main/post/orders": {"parameters": [param]}}))
        for legacy in ("consumes", "produces"):
            with self.assertRaisesRegex(ValueError, f"`{legacy}:` is not read"):
                svc.http_operations(_spec(main, **{"http/main/get/health": dict(_HEALTH, **{legacy: ["text/plain"]})}))

        ops = svc.http_operations(_spec(main, **{
            "http/main/post/orders": {"body": "protobuf::Order",
                                      "responses": {200: "json::Receipt", 400: "json::Error"}}}))
        self.assertEqual({k: ops[0].get(k) for k in ("bodyModel", "consumes", "responseModel", "produces")},
                         {"bodyModel": "Order", "consumes": "application/x-protobuf",
                          "responseModel": "Receipt", "produces": "application/json"})

    def test_uses_protobuf(self):
        main = {"http": ["main"]}
        json_only = _spec(main, **{"http/main/post/orders": {"body": "json::Order", "responses": {200: "json::Receipt"}}})
        self.assertFalse(svc.uses_protobuf(json_only))
        self.assertFalse(svc.uses_protobuf(_spec(main, **{"http/main/get/health": _HEALTH})))
        reads = _spec(main, **{"http/main/post/orders": {"body": "protobuf::Order", "responses": {204: "none"}}})
        self.assertTrue(svc.uses_protobuf(reads))
        writes = _spec(main, **{"http/main/get/orders": {"responses": {200: "protobuf::Receipt"}}})
        self.assertTrue(svc.uses_protobuf(writes))

    def test_protobuf_only_where_protobuf_is_used(self):
        main = {"http": ["main"]}
        ops = {op["key"]: op for op in svc.http_operations(_spec(main, **{
            "http/main/post/orders": {"body": "protobuf::Order", "responses": {204: "none"}},
            "http/main/post/receipts": {"body": "json::Order", "responses": {200: "protobuf::Receipt"}},
            "http/main/post/order": {"body": "json::Order", "responses": {200: "json::Receipt"}}}))}
        reads = gen.generate_endpoint_header(_spec(main), ops["http/main/post/orders"])
        self.assertIn('#include "generated/cpp/models/Order.pb.h"', reads)
        self.assertIn("#include <boxpp/service/http/HttpProtobufBody.hpp>", reads)
        writes = gen.generate_endpoint_header(_spec(main), ops["http/main/post/receipts"])
        self.assertIn('#include "generated/cpp/models/Receipt.pb.h"', writes)
        self.assertIn("#include <boxpp/adapters/protobuf/ProtobufMessageWriter.hpp>", writes)
        self.assertIn('#include "generated/cpp/models/Receipt.pb.h"',
                      gen.generate_result_impl(_spec(main), ops["http/main/post/receipts"]))
        json = gen.generate_endpoint_header(_spec(main), ops["http/main/post/order"])
        self.assertNotIn("protobuf", json.split("#define")[0])

    def test_http_list_bodies_and_responses(self):
        main = {"http": ["main"]}
        ops = svc.http_operations(_spec(main, **{
            "http/main/post/orders": {"body": "json::array<Order>",
                                      "responses": {200: "json::array<Receipt>"}},
            "http/main/post/order": {"body": "json::Order",
                                     "responses": {200: "json::Receipt"}}}))
        by_key = {op["key"]: op for op in ops}
        listed, single = by_key["http/main/post/orders"], by_key["http/main/post/order"]
        self.assertEqual((listed["bodyModel"], listed.get("bodyArray"), listed["responseModel"], listed.get("responseArray")),
                         ("Order", True, "Receipt", True))
        self.assertFalse(single.get("bodyArray") or single.get("responseArray"))

        header = gen.generate_endpoint_header(_spec(main), listed)
        self.assertIn("_REQUEST_ARRAY true", header)
        self.assertIn("ok(const std::vector<Receipt>& body)", gen.generate_result_header(_spec(main), listed))
        self.assertIn("_REQUEST_ARRAY false", gen.generate_endpoint_header(_spec(main), single))

        for body, error in (("protobuf::array<Order>", "a list is JSON only"),
                            ("json::array<array<Order>>", "only a model or `array<Model>`"),
                            ("json::optional<Order>", "only a model or `array<Model>`"),
                            ("multipart::array<Files>", "a list is JSON only"),
                            ("Order", "the body is `<encoding>::<Model>`"),
                            ("xml::Order", "unknown encoding `xml::`"),
                            ("sss::Order", "can't be `sss::` here")):
            with self.subTest(body=body):
                with self.assertRaisesRegex(ValueError, error):
                    svc.http_operations(_spec(main, **{"http/main/post/orders": {"body": body}}))
        with self.assertRaisesRegex(ValueError, "a list is JSON only"):
            svc.http_operations(_spec(main, **{"http/main/post/orders": {
                "responses": {200: "protobuf::array<Receipt>"}}}))

    def test_http_inputs_are_keys(self):
        main = {"http": ["main"]}
        op = svc.http_operations(_spec(main, **{"http/main/post/deposits": {
            "headers": ["x-request-id", "optional<x-trace-id>"], "query": "PlayerRef",
            "body": "json::array<Deposit>", "auth": "key(header x-api-key)", "responses": {200: "json::array<Receipt>"}}}))[0]
        self.assertEqual((op["queryModel"], op["bodyModel"], op.get("bodyArray"), op["auth"]["credential"]),
                         ("PlayerRef", "Deposit", True, "key"))
        self.assertEqual(op["headers"], [{"name": "x-request-id", "required": True},
                                         {"name": "x-trace-id", "required": False}])
        self.assertEqual(op["headerNames"], ["x-request-id", "x-trace-id"])
        multipart = svc.http_operations(_spec(main, **{"http/main/post/files": {"body": "multipart::Files",
                                                                                 "responses": {204: "none"}}}))[0]
        self.assertEqual((multipart.get("multipartModel"), multipart.get("bodyModel")), ("Files", None))

        for extra, error in (({"headers": "x-request-id"}, "`headers:` is a list"),
                             ({"headers": ["optional<x-request-id"]}, "header `optional<x-request-id`"),
                             ({"headers": ["x-request-id", "x-request-id"]}, "listed twice"),
                             ({"headers": ["X-Request-Id"]}, "header names are lowercase: `x-request-id`"),
                             ({"headers": ["optional<X-Trace-Id>"]}, "header names are lowercase: `optional<x-trace-id>`"),
                             ({"query": "json::PlayerRef"}, "`query:` is one model")):
            with self.subTest(extra=extra):
                with self.assertRaisesRegex(ValueError, error):
                    svc.http_operations(_spec(main, **{"http/main/post/deposits": extra}))

    def test_http_responses(self):
        main = {"http": ["main"]}
        op = svc.http_operations(_spec(main, **{"http/main/get/notes/{id}": {
            "query": "NoteRef", "auth": "jwt(bearer)",
            "responses": {200: "json::Note", "404": "json::Error", 409: "json::Conflict"}}}))[0]
        self.assertEqual([(r["code"], r["name"], r["model"]) for r in op["responses"]],
                         [(200, "ok", "Note"), (404, "notFound", "Error"), (409, "conflict", "Conflict")])
        self.assertEqual(svc.HTTP_STATUSES[207], "multiStatus", "a batch answers each item's status")
        self.assertEqual(op["derivedStatuses"], [400, 401, 500])
        self.assertEqual((op["successStatus"], op["responseModel"]), (200, "Note"))
        public = svc.http_operations(_spec(main, **{"http/main/get/health": _HEALTH}))[0]
        self.assertEqual(public["derivedStatuses"], [500], "no input, no auth: only an unsendable result is boxpp's")
        gone = svc.http_operations(_spec(main, **{"http/main/delete/notes": {"responses": {204: "none"}}}))[0]
        self.assertTrue(gone["responses"][0]["none"])

        result = gen.generate_result_header(_spec(main), op)
        for line in ("class HttpMainGetNotesIdResult : public boxpp::HttpResponse",
                     "static HttpMainGetNotesIdResult ok(const Note& body)",
                     "static HttpMainGetNotesIdResult notFound(const std::string& error",
                     "static HttpMainGetNotesIdResult conflict(const Conflict& body)",
                     "boxpp adds 400, 401, 500 by itself"):
            self.assertIn(line, result)
        endpoint = gen.generate_endpoint_header(_spec(main), op)
        self.assertIn("_RESULT HttpMainGetNotesIdResult", endpoint)
        self.assertIn('#include "generated/cpp/service/OrdersService/results/HttpMainGetNotesIdResult.hpp"', endpoint)
        self.assertNotIn("class ", endpoint)   # the Result is a file of its own

        for responses, error in (({}, "exactly one 2xx response"),
                                 ({200: "json::A", 201: "json::B"}, "exactly one 2xx response"),
                                 ({200: "json::A", 401: "json::Error"}, "401 is boxpp's"),
                                 ({200: "json::A", 500: "json::Error"}, "500 is boxpp's"),
                                 ({200: "json::A", 418: "json::Error"}, "status 418 isn't one boxpp answers with"),
                                 ({200: "json::A", "x": "json::Error"}, "`x` is not a status code"),
                                 ({200: "json::Error"}, "`Error` is an error body"),
                                 ({200: "json::A", 404: "protobuf::Error"}, "can't be `protobuf::` here"),
                                 ({200: "json::A", 404: {"description": "gone"}}, "not a mapping")):
            with self.subTest(responses=responses):
                with self.assertRaisesRegex(ValueError, error):
                    svc.http_operations(_spec(main, **{"http/main/get/x": {"responses": responses}}))

    def test_http_result_never_throws(self):
        """A null, refused or unwritable model is boxpp's 500 with a generic Error; the detail is
        only logged."""
        main = {"http": ["main"]}
        op = svc.http_operations(_spec(main, **{"http/main/get/notes/{id}": {
            "query": "NoteRef", "responses": {200: "json::Note", 404: "json::Error"}}}))[0]
        header = gen.generate_result_header(_spec(main), op)
        result = header + gen.generate_result_impl(_spec(main), op)
        self.assertNotIn("throw", result)
        self.assertNotIn("logic_error", result)
        self.assertNotIn("return", header)   # declared in results/<Result>.hpp, defined in its .cpp
        for line in ("static HttpMainGetNotesIdResult ok(const Note& body) noexcept;",
                     "static HttpMainGetNotesIdResult ok(const std::shared_ptr<Note>& body) noexcept;",
                     "static HttpMainGetNotesIdResult ok(const NoteValidator::CreateResult& made) noexcept;",
                     "static HttpMainGetNotesIdResult notFound(const std::string& error, "
                     "const std::optional<std::string>& code = std::nullopt) noexcept;",
                     "HttpMainGetNotesIdResult(std::uint16_t status, std::string body, std::string mime) noexcept;",
                     "HttpMainGetNotesIdResult HttpMainGetNotesIdResult::notFound(const std::string& error, "
                     "const std::optional<std::string>& code) noexcept\n{",
                     'return internalError("ok: no Note");',
                     'return internalError("ok: " + made.error.value_or("no Note"));',
                     'const boxpp::WriteResult<std::string> written = boxpp::serializeModel<Note, NoteValidator>(body, '
                     '"application/json");',
                     'return internalError("ok: " + written.error.value_or("Note not written"));',
                     'return HttpMainGetNotesIdResult(200, *written.data, "application/json");',
                     'spdlog::error("[http] 500 HttpMainGetNotesIdResult: {}", detail);',
                     'return HttpMainGetNotesIdResult(500, boxpp::httpErrorJson("Internal server error"), '
                     '"application/json");'):
            self.assertIn(line, result)
        # internalError() is private (below the public constructors): only the Result's members use it.
        self.assertLess(header.index("public:"), header.index("private:"))
        self.assertLess(header.index("private:"), header.index("internalError(const std::string& detail)"))
        header = gen.generate_endpoint_header(_spec(main), op)
        self.assertIn("#include <spdlog/spdlog.h>", header)
        self.assertNotIn("<stdexcept>", header)

        # A list is written element by element; one that fails is a 500 too.
        listed = svc.http_operations(_spec(main, **{"http/main/get/notes": {
            "responses": {200: "json::array<Note>"}}}))[0]
        listed_result = gen.generate_result_header(_spec(main), listed) + gen.generate_result_impl(_spec(main), listed)
        for line in ("static HttpMainGetNotesResult ok(const std::vector<Note>& body) noexcept",
                     "boxpp::serializeModel<std::vector<Note>, NoteValidator>(body, \"application/json\");",
                     "if (!written.ok() || !written.data)",
                     "static HttpMainGetNotesResult internalError(const std::string& detail) noexcept"):
            self.assertIn(line, listed_result)

        # A Result without a model response serializes nothing; its 500 is only for a failure
        # (Result::failed) whose status it doesn't declare.
        gone = svc.http_operations(_spec(main, **{"http/main/delete/notes": {"responses": {204: "none"}}}))[0]
        gone_result = gen.generate_result_header(_spec(main), gone) + gen.generate_result_impl(_spec(main), gone)
        self.assertNotIn("serializeModel", gone_result)
        self.assertIn('return internalError("failed: " + boxpp::failureText(failure));', gone_result)

    def test_service_wide_responses(self):
        main = {"http": ["main"]}
        ops = svc.http_operations(dict(_spec(main, **{
            "http/main/get/a": {"responses": {200: "json::A"}},
            "http/main/get/b": {"responses": {200: "json::B", 503: "json::Error"}}}),
            responses={503: "json::Error"}))
        self.assertEqual([[r["code"] for r in op["responses"]] for op in ops], [[200, 503], [200, 503]])
        with self.assertRaisesRegex(ValueError, "differs from the service-wide one"):
            svc.http_operations(dict(_spec(main, **{"http/main/get/a": {"responses": {200: "json::A", 503: "json::Busy"}}}),
                                     responses={503: "json::Error"}))
        with self.assertRaisesRegex(ValueError, "holds errors only"):
            svc.http_operations(dict(_spec(main, **{"http/main/get/a": {"responses": {200: "json::A"}}}),
                                     responses={200: "json::A"}))

    def test_http_path_parameters_are_the_query_models_fields(self):
        spec = self.models.attach(_spec({"http": ["admin"]}, **{
            "http/admin/get/orders/{order_id}": {"query": "OrderCreated"}}))
        with self.assertRaisesRegex(ValueError, "OrderCreated has no field order_id"):
            svc.http_operations(spec)

    def test_the_same_path_on_two_servers(self):
        ops = svc.http_operations(_spec({"http": ["public", "admin"]}, **{
            "http/public/get/health": _HEALTH, "http/admin/get/health": dict(_HEALTH, operationId="handleAdminHealth")}))
        self.assertEqual([(o["server"], o["route"]) for o in ops], [("public", "/health"), ("admin", "/health")])
        self.assertEqual([gen._http_key_to_filename(o) for o in ops], ["HttpPublicGetHealth", "HttpAdminGetHealth"])


def _family(name, field="type_id"):
    return f"""
        name: {name}
        type: object
        properties:
          {field}:
            type: u32
            unique: override
        """


def _message(name, family, type_id=None, field="type_id"):
    const = f"  {field}:\n    const: {type_id}\n" if type_id is not None else ""
    return f"name: {name}\ntype: {family}\nproperties:\n{const}  text:\n    type: string\n"


def _commands(name):
    return f"""
        name: {name}
        type: object
        properties:
          command:
            type: string
            pattern: "^[a-z0-9_]{{1,32}}$"
            unique: override
        """


def _command(name, family, command=None, description=None, fields=""):
    const = f"  command:\n    const: {command}\n" if command is not None else ""
    desc = f"description: {description or name}\n" if description != "" else ""
    props = f"properties:\n{const}{fields}" if const or fields else ""
    return f"name: {name}\ntype: {family}\n{desc}{props}"


class _Models:
    """A temporary spec/ tree (spec/models/*.yaml) the service spec is read from."""

    def __init__(self, models):
        self.tmp = tempfile.TemporaryDirectory()
        root = Path(self.tmp.name) / "spec"
        (root / "models").mkdir(parents=True)
        (root / "service").mkdir()
        for name, text in models.items():
            (root / "models" / name).write_text(textwrap.dedent(text), encoding="utf-8")
        self.service_spec = root / "service" / "OrdersService.yaml"

    def attach(self, spec):
        spec[svc.SPEC_PATH_KEY] = str(self.service_spec)
        return spec

    def close(self):
        self.tmp.cleanup()


class TestServiceSettings(unittest.TestCase):
    """`settings: <Model>`: the service's own settings, the `service` section of its settings JSON."""

    MODELS = {"OrdersSettings.yaml": "name: OrdersSettings\ntype: object\nproperties:\n  batch: u32\n"}

    def setUp(self):
        self.models = _Models(self.MODELS)

    def tearDown(self):
        self.models.close()

    def spec(self, **keys):
        return self.models.attach(_spec({"http": ["main"]}, **{"http/main/get/health": _HEALTH}, **keys))

    def test_none_without_the_key(self):
        spec = self.spec()
        self.assertIsNone(svc.service_settings(spec))
        self.assertNotIn("serviceSettings", gen.generate_header(spec))
        impl = gen.generate_impl(spec)
        # validate() refuses a `service` section the spec doesn't read.
        self.assertIn("a `service` section, but the service spec names no settings model", impl)
        self.assertIn("return {.value = ValidSettings(std::move(settings)), .error = std::nullopt};", impl)

    def test_the_named_model(self):
        spec = self.spec(settings="OrdersSettings")
        self.assertEqual(svc.service_settings(spec).model, "OrdersSettings")
        header = gen.generate_header(spec)
        impl = gen.generate_impl(spec)
        self.assertIn('#include "generated/cpp/models/OrdersSettings.hpp"', header)
        self.assertIn("  const OrdersSettings& serviceSettings() const noexcept;", header)
        self.assertIn("    const OrdersSettings::CPtr& service() const noexcept;", header)
        self.assertIn("  OrdersSettings::CPtr serviceSettings_;", header)
        self.assertNotIn("loadServiceSettings", header)
        self.assertNotIn("return", header)
        self.assertIn('#include "generated/cpp/models/OrdersSettingsValidator.hpp"', impl)
        # Validated before the service exists (validate()), so serviceSettings() is never null.
        self.assertIn("OrdersSettingsValidator::create<boxpp::NlohmannJsonReader>(*settings->service())", impl)
        self.assertIn("no `service` section; OrdersService reads its OrdersSettings from it", impl)
        self.assertIn("    , serviceSettings_(settings.service())", impl)
        self.assertIn("  return *serviceSettings_;", impl)
        self.assertNotIn("boxpp::fatal", impl)
        self.assertNotIn("throw", impl)

    def test_rejected(self):
        for value, message in (("orders_settings", "names the service's settings model"),
                               (["OrdersSettings"], "names the service's settings model"),
                               ("Missing", "has no model Missing")):
            with self.subTest(value=value):
                with self.assertRaisesRegex(svc.ServiceSpecError, message):
                    svc.service_settings(self.spec(settings=value))


class TestCalledServices(unittest.TestCase):
    """The services a service calls are `ClientSettings` fields of its settings model, not resources."""

    def test_client_resources_are_gone(self):
        with self.assertRaisesRegex(ResourceSpecError, r"`resources.clients` is gone — the services a service calls are "
                                                       r"`ClientSettings` fields of its settings model"):
            load_resources({"resources": {"http": ["main"], "clients": ["ledger_admin"]}})
        with self.assertRaisesRegex(svc.ServiceSpecError, r"client/ledger_admin: `client/<name>` keys are gone — .* "
                                                          r"`ClientSettings` fields of its settings model"):
            svc.http_operations(_spec({"http": ["main"]}, **{"http/main/get/health": _HEALTH,
                                                            "client/ledger_admin": {"service": "LedgerService",
                                                                                    "server": "admin"}}))

    def test_the_base_builds_no_clients(self):
        spec = _spec({"http": ["main"]}, **{"http/main/get/health": _HEALTH})
        header, impl = gen.generate_header(spec), gen.generate_impl(spec)
        for text in (header, impl):
            self.assertNotIn("Client", text.replace("HttpServiceBase", ""))
        self.assertNotIn(".clients", impl)
        self.assertNotIn("~OrdersServiceBase", header)


class TestAuth(unittest.TestCase):
    """`auth: <credential>(<place>)` on an HTTP endpoint, or at the root for every endpoint."""

    def ops(self, root=None, **endpoints):
        keys = {k: dict(_HEALTH, **v) for k, v in endpoints.items()}
        if root is not None:
            keys["auth"] = root
        return {op["key"]: op for op in svc.http_operations(_spec({"http": ["main"]}, **keys))}

    def test_the_four_forms(self):
        for text, parsed in (("key(header x-api-key)", {"credential": "key", "place": "header", "name": "x-api-key"}),
                             ("key(query access_key)", {"credential": "key", "place": "query", "name": "access_key"}),
                             ("key(bearer)", {"credential": "key", "place": "bearer", "name": "authorization"}),
                             ("jwt(bearer)", {"credential": "jwt", "place": "bearer", "name": "authorization"}),
                             ("jwt(header x-token)", {"credential": "jwt", "place": "header", "name": "x-token"}),
                             ("jwt(query token)", {"credential": "jwt", "place": "query", "name": "token"})):
            with self.subTest(auth=text):
                op = self.ops(**{"http/main/get/x": {"auth": text}})["http/main/get/x"]
                self.assertEqual(op["auth"], parsed)
                self.assertEqual(op["derivedStatuses"], [401, 500])
                self.assertEqual(gen.auth_text(op["auth"]), text)

    def test_root_auth_and_none(self):
        ops = self.ops("key(header x-api-key)", **{"http/main/get/a": {}, "http/main/get/b": {"auth": "jwt(bearer)"},
                                                   "http/main/get/health": {"auth": "none"}})
        self.assertEqual(ops["http/main/get/a"]["auth"]["name"], "x-api-key", "the root's, without its own")
        self.assertEqual(ops["http/main/get/b"]["auth"]["credential"], "jwt", "its own replaces the root's")
        self.assertNotIn("auth", ops["http/main/get/health"], "`auth: none`: public")
        self.assertEqual(ops["http/main/get/health"]["derivedStatuses"], [500])
        self.assertNotIn("auth", self.ops(**{"http/main/get/a": {}})["http/main/get/a"], "no auth anywhere: public")
        self.assertNotIn("auth", self.ops(**{"http/main/get/a": {"auth": "none"}})["http/main/get/a"])

    def test_endpoint_header_per_place(self):
        for text, call in (("key(header x-api-key)", 'BOXPP_AUTH_KEY(req, res, service->getHttpSettings(BOXPP_ENDPOINT_handleHealth_SERVER), '
                                                     'boxpp::headerCredential(req, "x-api-key"))'),
                           ("key(query access_key)", 'boxpp::queryCredential(req, "access_key"))'),
                           ("key(bearer)", "BOXPP_AUTH_KEY(req, res, service->getHttpSettings(BOXPP_ENDPOINT_handleHealth_SERVER), "
                                           "boxpp::bearerCredential(req))"),
                           ("jwt(bearer)", "BOXPP_AUTH_JWT(req, res, service->getHttpSettings(BOXPP_ENDPOINT_handleHealth_SERVER), "
                                           "boxpp::bearerCredential(req))")):
            with self.subTest(auth=text):
                spec = _spec({"http": ["main"]}, **{"http/main/get/x": dict(_HEALTH, auth=text)})
                header = gen.generate_endpoint_header(spec, svc.http_operations(spec)[0])
                self.assertIn(call, header)
        spec = _spec({"http": ["main"]}, **{"http/main/get/x": _HEALTH})
        self.assertIn("_AUTH_CHECK(req, res, service) /* no auth */", gen.generate_endpoint_header(spec, svc.http_operations(spec)[0]))

    def test_errors(self):
        for where, value, message in (
                ("endpoint", "api_key", r"api_key — write it in full: `auth: key\(header x-api-key\)`"),
                ("endpoint", "jwt", r"jwt — write it in full: `auth: jwt\(bearer\)`"),
                ("root", "api_key", r"`auth:` api_key — write it in full: `auth: key\(header x-api-key\)`"),
                ("endpoint", {"type": "api_key"}, "one value, not a mapping"),
                ("endpoint", 7, "`auth:` 7"),
                ("endpoint", "basic(header x)", "the credential is `key` .* or `jwt` .*, not `basic`"),
                ("endpoint", "key", r"`<credential>\(<place>\)`"),
                ("endpoint", "key()", "the place is `header <name>`, `query <name>` or `bearer`"),
                ("endpoint", "key(cookie session)", "the place is .* not `cookie session`"),
                ("endpoint", "key(header)", r"`header` names its header — `auth: key\(header x-api-key\)`"),
                ("endpoint", "key(query)", r"`query` names its parameter — `auth: key\(query access_key\)`"),
                ("endpoint", "key(header a b)", "`header` names its header"),
                ("endpoint", "key(bearer x)", r"`bearer` is always the authorization header — `auth: key\(bearer\)`"),
                ("endpoint", "key(header X-Api-Key)", r"header names are lowercase — `auth: key\(header x-api-key\)`"),
                ("endpoint", "key(header x_key!)", "is not a header name"),
                ("endpoint", "key(query a&b)", "is not a query parameter name"),
                ("root", "none", "`auth: none` at the root says nothing")):
            with self.subTest(where=where, value=value):
                with self.assertRaisesRegex(svc.ServiceSpecError, message):
                    if where == "root":
                        self.ops(value, **{"http/main/get/x": {}})
                    else:
                        self.ops(**{"http/main/get/x": {"auth": value}})

    def test_authorization_is_gone(self):
        for where, old, long_form in (("endpoint", "api_key", "key(header x-api-key)"), ("endpoint", "jwt", "jwt(bearer)"),
                                      ("root", "api_key", "key(header x-api-key)"),
                                      ("endpoint", {"type": "api_key"}, "key(header x-api-key)")):
            with self.subTest(where=where, old=old):
                with self.assertRaisesRegex(svc.ServiceSpecError,
                                            r"`authorization:` is `auth:` now, in its long form — `auth: " + re.escape(long_form)):
                    if where == "root":
                        svc.http_operations(_spec({"http": ["main"]}, authorization=old, **{"http/main/get/x": _HEALTH}))
                    else:
                        self.ops(**{"http/main/get/x": {"authorization": old}})
