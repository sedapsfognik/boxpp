#!/usr/bin/env python3

"""Tests for tools/boxpp_resources.py and the resources part of the service generator.

    python3 -m unittest core/tests/tools/test_boxpp_resources.py
"""

import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "..", "tools"))

from boxpp_resources import ResourceSpecError, accessor_name, load_resources, resolve  # noqa: E402
import service_code_generator as gen  # noqa: E402


def _spec(resources=None, **endpoints):
    spec = {"name": "OrdersService", "type": "service"}
    if resources is not None:
        spec["resources"] = resources
    spec.update(endpoints)
    return spec


_HEALTH = {"operationId": "handleHealth", "responses": {"200": {"description": "ok"}}}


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

    def test_only_one_is_the_default(self):
        self.assertEqual(resolve(self.res, "rabbitmq", None, "connection", "rmq/q@x/k"), "bus")

    def test_named(self):
        self.assertEqual(resolve(self.res, "http", "admin", "server", "http/get/x"), "admin")

    def test_several_need_a_name(self):
        with self.assertRaisesRegex(ResourceSpecError, "several http resources .*`server:`"):
            resolve(self.res, "http", None, "server", "http/get/x")

    def test_unknown_name(self):
        with self.assertRaisesRegex(ResourceSpecError, "'internal' is not a declared http resource"):
            resolve(self.res, "http", "internal", "server", "http/get/x")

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
            "http/get/public/health": dict(_HEALTH, server="public"),
            "http/get/private/orders": {"operationId": "handleOrders", "server": "admin",
                                        "responses": {"200": {"description": "ok"}}},
            "ws/orders.live": {"operationId": "handleLive"},
            "rmq/orders_queue@orders/orders.created": {
                "operationId": "handleCreated", "connection": "bus",
                "response": {"type": "publish", "connection": "partners", "exchange": "p", "routingKey": "k"}},
            "tgbot/command/start": {"operationId": "handleStart"},
        })

    def test_declared_resources(self):
        impl = gen.generate_impl(self.SPEC)
        self.assertIn('.http = {"public", "admin"}', impl)
        self.assertIn('.postgres = {"orders"}', impl)
        self.assertIn('.mysql = {}', impl)
        self.assertIn('.rabbitmq = {"bus", "partners"}', impl)
        self.assertIn("BaseService(std::move(settings), declaredResources())", impl)

    def test_typed_accessors(self):
        header = gen.generate_header(self.SPEC)
        self.assertIn('boxpp::PostgresClient& ordersPostgres() const { return getPostgres("orders"); }', header)
        self.assertIn('boxpp::RmqClient& partnersRmq() const { return getRmq("partners"); }', header)
        self.assertIn('::HttpServiceBase& adminHttp() const { return getHttpServer("admin"); }', header)
        self.assertIn('boxpp::TgBotClient& supportTgBot() const { return getTgBot("support"); }', header)
        self.assertIn('boxpp::RedisClient& cacheRedis() const { return getRedis("cache"); }', header)
        self.assertNotIn("#ifdef", header)

    def test_route_setup_only_for_declared_kinds(self):
        header = gen.generate_header(_spec({"http": ["main"]}, **{"http/get/health": _HEALTH}))
        self.assertIn("setupHttpRoutes() override", header)
        self.assertNotIn("setupRmqRoutes", header)
        self.assertNotIn("setupTgBotRoutes", header)

    def test_http_servers(self):
        ops = {op["name"]: op for op in gen._collect_operations(self.SPEC)}
        self.assertEqual(ops["handleHealth"]["server"], "public")
        self.assertEqual(ops["handleOrders"]["server"], "admin")
        header = gen.generate_endpoint_header(self.SPEC, ops["handleOrders"])
        self.assertIn('#define BOXPP_ENDPOINT_handleOrders_SERVER "admin"', header)

    def test_auth_uses_the_endpoints_server(self):
        spec = _spec({"http": ["admin"]}, **{"http/get/private/x": {
            "operationId": "handleX", "authorization": {"type": "api_key"},
            "responses": {"200": {"description": "ok"}}}})
        op = gen._collect_operations(spec)[0]
        self.assertIn("service->getHttpSettings(BOXPP_ENDPOINT_handleX_SERVER)", gen.generate_endpoint_header(spec, op))

    def test_rmq_connections(self):
        op = gen._collect_rmq_operations(self.SPEC)[0]
        header = gen.generate_rmq_endpoint_header(self.SPEC, op)
        self.assertIn('#define BOXPP_ENDPOINT_handleCreated_CONNECTION "bus"', header)
        self.assertIn('#define BOXPP_ENDPOINT_handleCreated_RESPONSE_CONNECTION "partners"', header)

    def test_rmq_response_defaults_to_the_consuming_connection(self):
        spec = _spec({"rabbitmq": ["bus"]}, **{"rmq/q@x/k": {"operationId": "h", "response": {"exchange": "e"}}})
        op = gen._collect_rmq_operations(spec)[0]
        self.assertEqual((op["connection"], op["responseConnection"]), ("bus", "bus"))

    def test_ws_and_tgbot(self):
        ws = gen._collect_ws_operations(self.SPEC)[0]
        self.assertIn('#define BOXPP_WS_ENDPOINT_handleLive_SERVER "live"', gen.generate_ws_endpoint_header(self.SPEC, ws))
        tg = gen._collect_tgbot_operations(self.SPEC)[0]
        self.assertIn('#define BOXPP_TG_ENDPOINT_handleStart_BOT "support"', gen.generate_tgbot_endpoint_header(self.SPEC, tg))

    def test_endpoint_without_its_kind_declared(self):
        with self.assertRaisesRegex(ResourceSpecError, "needs a http resource"):
            gen._collect_operations(_spec({"redis": ["cache"]}, **{"http/get/health": _HEALTH}))

    def test_ambiguous_endpoint(self):
        with self.assertRaisesRegex(ResourceSpecError, "several rabbitmq resources"):
            gen._collect_rmq_operations(_spec({"rabbitmq": ["a", "b"]}, **{"rmq/q@x/k": {"operationId": "h"}}))


if __name__ == "__main__":
    unittest.main()
