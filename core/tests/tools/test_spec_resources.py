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
from boxpp_codegen.spec import settings  # noqa: E402
from boxpp_codegen.spec.models import flatten_model, load_spec  # noqa: E402
from boxpp_codegen.spec.types import load_registry  # noqa: E402
import yaml  # noqa: E402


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
        self.assertEqual(accessor_name("cache", "redis"), "getCacheRedis")
        self.assertEqual(accessor_name("user_cache", "redis"), "getUserCacheRedis")
        self.assertEqual(accessor_name("orders", "postgres"), "getOrdersPostgres")
        self.assertEqual(accessor_name("public", "websocket"), "getPublicWs")
        self.assertEqual(accessor_name("main", "tgbot"), "getMainTgBot")
        self.assertEqual(accessor_name("bus", "rabbitmq"), "getBusRmq")
        self.assertEqual(accessor_name("admin", "http"), "getAdminHttp")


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
        # Each declared resource's settings is its field of the settings model (`<name>_<kind>`), handed
        # to BaseService by name: no name is matched against the settings.
        impl = gen.generate_impl(self.SPEC)
        self.assertIn('.name     = "public",\n              .settings = std::shared_ptr<const HttpSettings>(settings, &settings->publicHttp()),', impl)
        self.assertIn('.settings = std::shared_ptr<const DbSettings>(settings, &settings->ordersPostgres()),', impl)
        self.assertIn('.settings = std::shared_ptr<const RmqSettings>(settings, &settings->partnersRmq()),', impl)
        self.assertIn("      .mysql = {},", impl)
        self.assertIn("    : BaseService(getResources(settings))", impl)
        self.assertNotIn("declaredResources", impl)

    def test_typed_accessors(self):
        header = gen.generate_header(self.SPEC)
        impl = gen.generate_impl(self.SPEC)
        for cpp_type, accessor, call in (("boxpp::PostgresClient", "getOrdersPostgres", 'getPostgres("orders")'),
                                         ("boxpp::RmqClient", "getPartnersRmq", 'getRmq("partners")'),
                                         ("::HttpServiceBase", "getAdminHttp", 'getHttpServer("admin")'),
                                         ("boxpp::TgBotClient", "getSupportTgBot", 'getTgBot("support")'),
                                         ("boxpp::RedisClient", "getCacheRedis", 'getRedis("cache")')):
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

    def test_idempotent(self):
        # `idempotent: false` keeps an endpoint from being called at least once; the default is true.
        main = {"http": ["main"], "rabbitmq": ["bus"]}
        ops = {op["key"]: op for op in svc.http_operations(_spec(main, **{
            "http/main/get/health": _HEALTH,
            "http/main/post/charge": dict(_HEALTH, operationId="handleCharge", idempotent=False),
            "http/main/post/approve": dict(_HEALTH, operationId="handleApprove", idempotent=True)}))}
        self.assertTrue(ops["http/main/get/health"]["idempotent"])
        self.assertFalse(ops["http/main/post/charge"]["idempotent"])
        self.assertTrue(ops["http/main/post/approve"]["idempotent"])
        for value in ("no", 0, "false", None):
            with self.subTest(value=value):
                with self.assertRaisesRegex(svc.ServiceSpecError, r"http/main/post/charge: `idempotent:` is true or false"):
                    svc.http_operations(_spec(main, **{"http/main/post/charge": dict(_HEALTH, idempotent=value)}))
        with self.assertRaisesRegex(svc.ServiceSpecError, r"rmq/bus/orders: `idempotent:` is for HTTP endpoints"):
            svc.http_operations(_spec(main, **{"http/main/get/health": _HEALTH,
                                               "rmq/bus/orders": {"bindings": [], "idempotent": False}}))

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

    def test_http_optional_response(self):
        # `200: json::optional<Model>`: the model or null, a read that may find nothing (boxpp's contract
        # between services: a 404 is a path nothing answers, never "no such record").
        main = {"http": ["main"]}
        op = svc.http_operations(_spec(main, **{
            "http/main/get/receipt": {"responses": {200: "json::optional<Receipt>"}}}))[0]
        self.assertEqual((op["responseModel"], op.get("responseOptional"), op.get("responseArray")), ("Receipt", True, None))
        header = gen.generate_result_header(_spec(main), op)
        self.assertIn("static HttpMainGetReceiptResult ok(const std::optional<Receipt>& body) noexcept;", header)
        self.assertIn("static HttpMainGetReceiptResult of(const boxpp::ServiceResult<std::optional<Receipt>>& outcome) noexcept;", header)
        impl = gen.generate_result_impl(_spec(main), op)
        self.assertIn('    return HttpMainGetReceiptResult(200, "null", "application/json");', impl)
        self.assertIn("serializeModel<Receipt, ReceiptValidator>(*body,", impl)

        for responses, error in (({200: "json::Receipt", 404: "json::optional<Receipt>"}, "`json::optional<Model>` is a 2xx response"),
                                 ({200: "protobuf::optional<Receipt>"}, r"an optional response is JSON only \(`json::optional<Model>`\)"),
                                 ({200: "json::optional<Error>"}, "`Error` is an error body")):
            with self.subTest(responses=responses):
                with self.assertRaisesRegex(ValueError, error):
                    svc.http_operations(_spec(main, **{"http/main/get/receipt": {"responses": responses}}))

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
        self.assertIn('return internalError("failed: " + boxpp::errorText(failure));', gone_result)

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

    def write(self, spec):
        """The spec on disk too (its generated settings model is read from it), and attached."""
        self.service_spec.write_text(yaml.safe_dump({k: v for k, v in spec.items() if k != svc.SPEC_PATH_KEY}),
                                     encoding="utf-8")
        svc._PROTOCOLS.clear()
        return self.attach(spec)

    def close(self):
        self.tmp.cleanup()


class TestServiceSettings(unittest.TestCase):
    """The settings model: generated from `resources:` (<Name>SettingsBase), or the spec's `settings:`
    derived from it; the settings JSON is that one model, flat."""

    MODELS = {"OrdersSettings.yaml": "name: OrdersSettings\ntype: OrdersServiceSettingsBase\nproperties:\n  batch: u32\n",
              "Loose.yaml": "name: Loose\ntype: object\nproperties:\n  batch: u32\n"}

    def setUp(self):
        self.models = _Models(self.MODELS)

    def tearDown(self):
        self.models.close()

    def spec(self, **keys):
        return self.models.write(_spec({"http": ["main"], "postgres": ["orders"]}, **{"http/main/get/health": _HEALTH}, **keys))

    def test_the_generated_model(self):
        data = settings.settings_base_spec(self.spec(), "OrdersService.yaml")
        self.assertEqual(data["name"], "OrdersServiceSettingsBase")
        self.assertEqual(data["properties"], {
            "base": {"type": "BaseSettings", "description": "The service's name, logs and crash dumps"},
            "main_http": {"type": "HttpSettings", "description": "resources.http 'main'"},
            "orders_postgres": {"type": "DbSettings", "description": "resources.postgres 'orders'"}})
        self.assertTrue(data["strict"])
        self.assertEqual([settings.resource_key(k, "x") for k in ("http", "rabbitmq", "websocket", "tgbot")],
                         ["x_http", "x_rmq", "x_ws", "x_tg_bot"])
        # Read from the service spec itself: `<spec>.yaml#settings`.
        self.assertEqual(load_spec(settings.settings_path(self.models.service_spec))["name"], "OrdersServiceSettingsBase")

    def test_none_without_the_key(self):
        spec = self.spec()
        self.assertIsNone(svc.service_settings(spec))
        self.assertEqual(svc.settings_model(spec).model, "OrdersServiceSettingsBase")
        header, impl = gen.generate_header(spec), gen.generate_impl(spec)
        self.assertIn('#include "generated/cpp/models/OrdersServiceSettingsBase.hpp"', header)
        self.assertIn("  using SettingsModel = OrdersServiceSettingsBase;", header)
        self.assertIn("  const OrdersServiceSettingsBase& getSettings() const noexcept;", header)
        self.assertIn(" protected:\n  explicit OrdersServiceBase(const OrdersServiceSettingsBase& settings) noexcept;", header)
        for gone in ("ValidSettings", "validate(", "serviceSettings", "declaredResources", "settingsProblems"):
            self.assertNotIn(gone, header + impl)

    def test_the_named_model(self):
        spec = self.spec(settings="OrdersSettings")
        self.assertEqual(svc.service_settings(spec).model, "OrdersSettings")
        header = gen.generate_header(spec)
        impl = gen.generate_impl(spec)
        self.assertIn('#include "generated/cpp/models/OrdersSettings.hpp"', header)
        self.assertIn("  using SettingsModel = OrdersSettings;", header)
        self.assertIn("  const OrdersSettings& getSettings() const noexcept;", header)
        self.assertIn("  std::shared_ptr<const OrdersSettings> settings_;", header)
        self.assertNotIn("return", header)
        self.assertIn("    : OrdersServiceBase(std::make_shared<const OrdersSettings>(settings))", impl)
        # boxpp::runService reads the settings JSON through the generated base.
        self.assertIn("  static boxpp::CreateResult<OrdersSettings> readSettings(const std::string& json) noexcept;", header)
        self.assertIn("  return OrdersSettingsValidator::create<boxpp::NlohmannJsonReader>(json);", impl)
        self.assertIn('#include "generated/cpp/models/OrdersSettingsValidator.hpp"', impl)
        self.assertIn("  return *settings_;", impl)
        self.assertNotIn("throw", impl)

    def test_a_derived_settings_model_is_strict_and_flat(self):
        spec = self.spec(settings="OrdersSettings")
        flat = flatten_model(self.models.service_spec.parent.parent / "models" / "OrdersSettings.yaml",
                             load_registry(str(self.models.service_spec)))
        self.assertEqual(flat.chain, ["OrdersSettings", "OrdersServiceSettingsBase"])
        self.assertEqual(list(flat.data["properties"]), ["base", "main_http", "orders_postgres", "batch"])
        self.assertTrue(flat.data["strict"], "a settings model refuses unknown keys")
        self.assertIsNotNone(spec)

    def test_rejected(self):
        for value, message in (("orders_settings", "names the service's settings model"),
                               (["OrdersSettings"], "names the service's settings model"),
                               ("Missing", "has no model Missing"),
                               ("Loose", r"`settings: Loose`: Loose derives from the settings model generated from the "
                                         r"spec's resources: `type: OrdersServiceSettingsBase`")):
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
    """`auth: <credential>(<place>)` on an HTTP endpoint; none at the root."""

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

    def test_per_endpoint_only(self):
        ops = self.ops(**{"http/main/get/a": {"auth": "key(header x-api-key)"}, "http/main/get/health": {}})
        self.assertEqual(ops["http/main/get/a"]["auth"]["name"], "x-api-key")
        self.assertNotIn("auth", ops["http/main/get/health"], "no `auth:`: public")
        self.assertEqual(ops["http/main/get/health"]["derivedStatuses"], [500])
        for root in ("key(header x-api-key)", "none"):
            with self.subTest(root=root):
                with self.assertRaisesRegex(svc.ServiceSpecError, r"`auth:` at the root — auth is set per endpoint: give each "
                                                                  r"HTTP endpoint its own `auth:`"):
                    self.ops(root, **{"http/main/get/a": {}})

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
                ("endpoint", "none", "none — a public endpoint has no `auth:`; leave it out")):
            with self.subTest(where=where, value=value):
                with self.assertRaisesRegex(svc.ServiceSpecError, message):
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


class TestMessageTypes(unittest.TestCase):
    """Families: a base with a `unique: override` field; each message fixes it with `const:`."""

    def types(self, models):
        m = _Models(models)
        try:
            return svc.message_types(m.attach({}))
        finally:
            m.close()

    def test_families_number_their_own_messages(self):
        types = self.types({
            "PublicMessage.yaml": _family("PublicMessage"),
            "AdminMessage.yaml": _family("AdminMessage"),
            "Echo.yaml": _message("Echo", "PublicMessage", 1),
            "GetNote.yaml": _message("GetNote", "PublicMessage", 2),
            "NotesPage.yaml": _message("NotesPage", "AdminMessage", 1),
            "Plain.yaml": "name: Plain\ntype: object\nproperties:\n  x:\n    type: bool\n",
        })
        self.assertEqual({n: (t.family, t.field, t.value) for n, t in types.items()}, {
            "PublicMessage": ("PublicMessage", "type_id", None),
            "AdminMessage": ("AdminMessage", "type_id", None),
            "Echo": ("PublicMessage", "type_id", 1),
            "GetNote": ("PublicMessage", "type_id", 2),
            "NotesPage": ("AdminMessage", "type_id", 1),
        })

    def test_an_intermediate_model_belongs_to_its_familys_root(self):
        types = self.types({
            "PublicMessage.yaml": _family("PublicMessage"),
            "NoteMessage.yaml": _message("NoteMessage", "PublicMessage"),
            "GetNote.yaml": "name: GetNote\ntype: NoteMessage\nproperties:\n  type_id:\n    const: 3\n",
        })
        self.assertEqual((types["GetNote"].family, types["GetNote"].value), ("PublicMessage", 3))
        self.assertIsNone(types["NoteMessage"].value)

    def test_a_type_id_is_unique_within_its_family(self):
        with self.assertRaisesRegex(ValueError, "type_id 1 is already Echo's — within the PublicMessage family"):
            self.types({"PublicMessage.yaml": _family("PublicMessage"),
                        "Echo.yaml": _message("Echo", "PublicMessage", 1),
                        "Ping.yaml": _message("Ping", "PublicMessage", 1)})

    def test_one_type_field_per_message(self):
        with self.assertRaisesRegex(ValueError, "2 `unique: override` fields"):
            self.types({"A.yaml": _family("A"),
                        "B.yaml": "name: B\ntype: A\nproperties:\n  kind:\n    type: u8\n    unique: override\n"})

    def test_model_rule_errors_surface(self):
        with self.assertRaisesRegex(ValueError, "can only be `override`"):
            self.types({"A.yaml": _family("A").replace("unique: override", "unique: true")})


def _ws(**keys):
    return _spec({"websocket": ["public", "admin"]}, **keys)


_MESSAGES = {
    "Echo": svc.MessageType("Echo", "PublicMessage", "type_id", 1, "Echo.yaml"),
    "GetNote": svc.MessageType("GetNote", "PublicMessage", "type_id", 2, "GetNote.yaml"),
    "NotesPage": svc.MessageType("NotesPage", "AdminMessage", "type_id", 1, "NotesPage.yaml"),
    "PublicMessage": svc.MessageType("PublicMessage", "PublicMessage", "type_id", None, "PublicMessage.yaml"),
}


def _handler(model, **extra):
    op = {"operationId": f"handle{model}",
          "response": "json::Reply"}
    op.update(extra)
    return {k: v for k, v in op.items() if v is not None}

class TestWsMessages(unittest.TestCase):
    def collect(self, **keys):
        return svc.ws_operations(_ws(**keys), _MESSAGES)

    def test_two_servers_two_messages_each(self):
        ops = self.collect(**{"ws/public/Echo": _handler("Echo"), "ws/public/GetNote": _handler("GetNote"),
                              "ws/admin/NotesPage": _handler("NotesPage")})
        self.assertEqual([(o["path"], o["server"], o["typeId"], o["family"], o["bodyModel"]) for o in ops], [
            ("/public", "public", 1, "PublicMessage", "Echo"),
            ("/public", "public", 2, "PublicMessage", "GetNote"),
            ("/admin", "admin", 1, "AdminMessage", "NotesPage"),
        ])
        self.assertEqual(gen._ws_key_to_filename(ops[1]), "WsPublicGetNote")

    def test_default_handler_name(self):
        op = self.collect(**{"ws/admin/NotesPage": _handler("NotesPage", operationId=None)})[0]
        self.assertEqual(op["name"], "handleWsAdminNotesPage")

    def assertRejected(self, keys, message):
        with self.assertRaisesRegex(ValueError, message):
            self.collect(**keys)

    def test_rules(self):
        self.assertRejected({"ws/public/Echo": _handler("Echo"), "ws/public/NotesPage": _handler("NotesPage")},
                            "NotesPage is a AdminMessage, but the 'public' server takes PublicMessage")
        self.assertRejected({"ws/public/Plain": _handler("Plain")}, "Plain is not a message")
        self.assertRejected({"ws/public/PublicMessage": _handler("PublicMessage")}, "leaves type_id open")
        self.assertRejected({"ws/public/Echo": _handler("Echo", typeId=1)}, "`typeId:` belongs in the Echo spec")
        self.assertRejected({"ws/public/Echo": _handler("Echo", server="admin")}, "`server:` belongs in the key")
        self.assertRejected({"ws/public/Echo": dict(_handler("Echo"), parameters=[{"application/json": "Echo"}])},
                            "`parameters:` is gone")
        self.assertRejected({"ws/public/Echo": dict(_handler("Echo"), body="json::Echo")}, "takes no `body:`")
        self.assertRejected({"ws/public/Echo": _handler("Echo", response=None)}, "`response:`")
        self.assertRejected({"ws/public/Echo": _handler("Echo", response={"application/json": "Reply"})}, "not a mapping")
        self.assertRejected({"ws/public/Echo": _handler("Echo", response="json::array<Reply>")}, "one model, not a list")
        self.assertRejected({"ws/public/echo": _handler("echo")}, "PascalCase")
        self.assertRejected({"ws/public": _handler("Echo")}, "`ws/<server>/<Model>`")
        self.assertRejected({"ws/public/x/Echo": _handler("Echo")}, "`ws/<server>/<Model>`")
        self.assertRejected({"ws/nope/Echo": _handler("Echo")}, "not a declared websocket resource")

class TestTgMessages(unittest.TestCase):
    """tgbot/<bot>/<Model>: a command of the bot's family; tgbot/<bot>/text: plain text."""

    MODELS = {
        "MainCommand.yaml": _commands("MainCommand"),
        "SupportCommand.yaml": _commands("SupportCommand"),
        "Start.yaml": _command("Start", "MainCommand", "start", "Greet"),
        "Refund.yaml": _command("Refund", "MainCommand", "refund", "Refund an order",
                                "  order_id:\n    type: u64\n  reason:\n    type: string\n"),
        "Lookup.yaml": _command("Lookup", "MainCommand", "lookup", "Look up",
                                "  id:\n    type: uuid\n"),
        "Welcome.yaml": _command("Welcome", "SupportCommand", "start", "Welcome"),
        "Quiet.yaml": _command("Quiet", "MainCommand", "quiet", ""),
        "Open.yaml": _command("Open", "MainCommand"),
        "Ping.yaml": _message("Ping", "LiveMessage", 1),
        "LiveMessage.yaml": _family("LiveMessage"),
        "Words.yaml": "name: Words\ntype: object\nproperties:\n  text:\n    type: string\n",
    }

    @classmethod
    def setUpClass(cls):
        cls.models = _Models(cls.MODELS)

    @classmethod
    def tearDownClass(cls):
        cls.models.close()

    def collect(self, **keys):
        spec = self.models.attach(_spec({"tgbot": ["main", "support"]}, **keys))
        return svc.tgbot_operations(spec)

    def test_two_bots_with_their_families(self):
        ops = self.collect(**{
            "tgbot/main/Start": {},
            "tgbot/main/Refund": {"operationId": "handleRefund"},
            "tgbot/main/text": {"body": "sss::Words"},
            "tgbot/support/Welcome": {},
        })
        self.assertEqual([(o["bot"], o["kind"], o["command"], o["model"], o["usage"], o["restOfLine"]) for o in ops], [
            ("main", "command", "start", "Start", "/start", False),
            ("main", "command", "refund", "Refund", "/refund <order_id> <reason…>", True),
            ("main", "text", "", "Words", "<text…>", True),
            ("support", "command", "start", "Welcome", "/start", False),
        ])
        self.assertEqual([o["name"] for o in ops], ["handleTgMainStart", "handleRefund", "handleTgMainText",
                                                     "handleTgSupportWelcome"])
        self.assertEqual([gen._tgbot_key_to_filename(o) for o in ops],
                         ["TgMainStart", "TgMainRefund", "TgMainText", "TgSupportWelcome"])
        self.assertEqual(ops[1]["description"], "Refund an order")

    def test_a_pattern_type_is_one_word(self):
        op = self.collect(**{"tgbot/main/Lookup": {}})[0]
        self.assertEqual((op["usage"], op["restOfLine"]), ("/lookup <id>", False))

    def test_untyped_text(self):
        op = self.collect(**{"tgbot/main/text": {"operationId": "h"}})[0]
        self.assertEqual((op["kind"], op["model"], op["usage"]), ("text", None, ""))

    def assertRejected(self, keys, message):
        with self.assertRaisesRegex(ValueError, message):
            self.collect(**keys)

    def test_rules(self):
        self.assertRejected({"tgbot/main/Start": {}, "tgbot/main/Welcome": {}},
                            "Welcome is a SupportCommand, but the 'main' bot takes MainCommand")
        self.assertRejected({"tgbot/main/Words": {}}, "Words is not a message")
        self.assertRejected({"tgbot/main/Ping": {}}, "told apart by an integer")
        self.assertRejected({"tgbot/main/Open": {}}, "leaves command open")
        self.assertRejected({"tgbot/main/Quiet": {}}, "needs a `description:`")
        self.assertRejected({"tgbot/main/Start": {"bot": "main"}}, "`bot:` belongs in the key")
        self.assertRejected({"tgbot/main/Start": {"parameters": [{"application/sss": "Start"}]}}, "`parameters:` is gone")
        self.assertRejected({"tgbot/main/Start": {"body": "sss::Start"}}, "a command takes no `body:`")
        self.assertRejected({"tgbot/main/text": {"body": "sss::Start"}}, "plain text takes a model of no family")
        self.assertRejected({"tgbot/main/text": {"body": "json::Words"}}, "can't be `json::` here")
        self.assertRejected({"tgbot/main/text": {"body": "sss::Nope"}}, "not a model")
        self.assertRejected({"tgbot/main/start": {}}, "PascalCase")
        self.assertRejected({"tgbot/command/start": {}}, "are gone")
        self.assertRejected({"tgbot/message/Words": {}}, "are gone")
        self.assertRejected({"tgbot/message": {}}, "are gone")
        self.assertRejected({"tgbot/main": {}}, "`tgbot/<bot>/<Model>`")
        self.assertRejected({"tgbot/nope/Start": {}}, "not a declared tgbot resource")

    def test_ws_rejects_a_string_family(self):
        spec = self.models.attach(_spec({"websocket": ["live"]}, **{"ws/live/Start": _handler("Start")}))
        with self.assertRaisesRegex(ValueError, "told apart by a string"):
            svc.ws_operations(spec)

class TestRmqQueues(unittest.TestCase):
    """rmq/<connection>/<queue>: a queue and its bindings; rmq/<connection>/<queue>/<Model>: a message it takes."""

    MODELS = {
        "DemoCommand.yaml": _family("DemoCommand"),
        "EchoCommand.yaml": _message("EchoCommand", "DemoCommand", 1),
        "StoreNote.yaml": _message("StoreNote", "DemoCommand", 2),
        "OpenCommand.yaml": _message("OpenCommand", "DemoCommand"),
        "DemoEvent.yaml": _commands("DemoEvent").replace("command:", "event:"),
        "Echoed.yaml": "name: Echoed\ntype: DemoEvent\nproperties:\n  event:\n    const: echoed\n",
        "Plain.yaml": "name: Plain\ntype: object\nproperties:\n  x:\n    type: bool\n",
        "Other.yaml": "name: Other\ntype: object\nproperties:\n  y:\n    type: bool\n",
    }
    QUEUE = {"bindings": [{"exchange": "demo.events", "routingKey": "demo.commands.#"}]}

    @classmethod
    def setUpClass(cls):
        cls.models = _Models(cls.MODELS)

    @classmethod
    def tearDownClass(cls):
        cls.models.close()

    def spec(self, **keys):
        return self.models.attach(_spec({"rabbitmq": ["bus", "partners"]}, **keys))

    def collect(self, **keys):
        return svc.rmq_operations(self.spec(**keys))

    def test_two_queues_two_families(self):
        keys = {
            "rmq/bus/demo_commands": self.QUEUE,
            "rmq/bus/demo_commands/EchoCommand": {"response": {"exchange": "demo.events", "routingKey": "demo.events.echoed",
                                                                "body": "json::Echoed"}},
            "rmq/bus/demo_commands/StoreNote": {"operationId": "handleStore"},
            "rmq/partners/demo_events": {"bindings": [{"exchange": "demo.events", "routingKey": "demo.events.#"},
                                                      {"exchange": "other", "routingKey": "*.echoed"}]},
            "rmq/partners/demo_events/Echoed": {},
        }
        ops = self.collect(**keys)
        self.assertEqual([(o["connection"], o["queue"], o["bodyModel"], o["discriminator"]) for o in ops], [
            ("bus", "demo_commands", "EchoCommand", "1"),
            ("bus", "demo_commands", "StoreNote", "2"),
            ("partners", "demo_events", "Echoed", '"echoed"'),
        ])
        self.assertEqual([o["name"] for o in ops], ["handleRmqDemoCommandsEchoCommand", "handleStore",
                                                     "handleRmqDemoEventsEchoed"])
        self.assertEqual(gen._rmq_key_to_filename(ops[1]), "RmqDemoCommandsStoreNote")
        echo = gen.generate_rmq_endpoint_header(self.spec(**keys), ops[0])
        self.assertIn('#define BOXPP_ENDPOINT_handleRmqDemoCommandsEchoCommand_DISCRIMINATOR "1"', echo)
        self.assertIn('#define BOXPP_ENDPOINT_handleRmqDemoCommandsEchoCommand_RESPONSE_ROUTING_KEY "demo.events.echoed"', echo)
        echoed = gen.generate_rmq_endpoint_header(self.spec(**keys), ops[2])
        self.assertIn('#define BOXPP_ENDPOINT_handleRmqDemoEventsEchoed_DISCRIMINATOR "\\"echoed\\""', echoed)
        self.assertIn("#define BOXPP_ENDPOINT_handleRmqDemoEventsEchoed_RESPONSE_TYPE void", echoed)
        table = gen._rmq_queue_table(self.spec(**keys))
        self.assertIn('{ "bus", "demo_commands", "type_id", { { "demo.events", "demo.commands.#" } } },', table)
        self.assertIn('{ "partners", "demo_events", "event", { { "demo.events", "demo.events.#" }, '
                      '{ "other", "*.echoed" } } },', table)

    def test_a_one_message_queue_takes_any_model(self):
        ops = self.collect(**{"rmq/bus/q": self.QUEUE, "rmq/bus/q/Plain": {}})
        self.assertEqual(ops[0]["discriminator"], "")
        self.assertIn('{ "bus", "q", "", ', gen._rmq_queue_table(self.spec(**{"rmq/bus/q": self.QUEUE,
                                                                             "rmq/bus/q/Plain": {}})))

    def assertRejected(self, keys, message):
        with self.assertRaisesRegex(ValueError, message):
            self.collect(**keys)

    def test_rules(self):
        q = {"rmq/bus/q": self.QUEUE}
        self.assertRejected(dict(q, **{"rmq/bus/q/Plain": {}, "rmq/bus/q/Other": {}}), "so they are one family")
        self.assertRejected(dict(q, **{"rmq/bus/q/EchoCommand": {}, "rmq/bus/q/Echoed": {}}),
                            "Echoed is a DemoEvent, but the queue q takes DemoCommand")
        self.assertRejected(dict(q, **{"rmq/bus/q/EchoCommand": {}, "rmq/bus/q/OpenCommand": {}}), "leaves type_id open")
        self.assertRejected(q, "takes no messages")
        self.assertRejected({"rmq/bus/q/Plain": {}}, "there is no queue `rmq/bus/q`")
        self.assertRejected(dict(q, **{"rmq/bus/q/Plain": {"connection": "bus"}}), "`connection:` belongs in the key")
        self.assertRejected(dict(q, **{"rmq/bus/q/Plain": {"parameters": [{"application/json": "Plain"}]}}), "`parameters:` is gone")
        self.assertRejected(dict(q, **{"rmq/bus/q/Plain": {"body": "json::Plain"}}), "takes no `body:`")
        self.assertRejected(dict(q, **{"rmq/bus/q/Nope": {}}), "not a model of the protocol")
        self.assertRejected(dict(q, **{"rmq/bus/q/Plain": {"response": {"exchange": "e", "routingKey": "a.*",
                                                                        "body": "json::Other"}}}), "exact key")
        self.assertRejected(dict(q, **{"rmq/bus/q/Plain": {"response": {"exchange": "e", "routingKey": "a",
                                                                        "application/json": "Other"}}}), "not a media-type key")
        self.assertRejected(dict(q, **{"rmq/bus/q/Plain": {"response": {"exchange": "e", "routingKey": "a",
                                                                        "body": "Other"}}}), "`<encoding>::<Model>`")
        self.assertRejected(dict(q, **{"rmq/bus/q/Plain": {"response": {"exchange": "e"}}}), "needs `exchange:`, `routingKey:`")
        self.assertRejected({"rmq/bus/q": {}}, "`bindings:`")
        self.assertRejected({"rmq/bus/q": {"bindings": [{"exchange": "e"}]}}, "a binding is")
        self.assertRejected({"rmq/bus/q": dict(self.QUEUE, operationId="h")}, "holds its `bindings:` only")
        self.assertRejected({"rmq/orders_queue@orders/orders.created": {}}, "are gone")
        self.assertRejected({"rmq/bus/q/x/Plain": {}}, "`rmq/<connection>/<queue>/<Model>`")
        self.assertRejected({"rmq/nope/q": self.QUEUE}, "not a declared rabbitmq resource")

if __name__ == "__main__":
    unittest.main()


