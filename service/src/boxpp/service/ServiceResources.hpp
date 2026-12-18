#pragma once

// Named resources: a service talks to any number of HTTP servers, MySQL and PostgreSQL databases, Redis
// instances, RabbitMQ connections, WebSocket servers and Telegram bots, each known by a name.
//
// The service spec declares the names (its `resources:` block); the settings JSON has one key per
// declared name, `<name>_<kind>`, a field of the service's settings model (generated from the spec:
// <Name>SettingsBase, spec/settings.py in tools/):
//
//   # spec/service/OrdersService.yaml        // settings.json
//   resources:                                 "orders_postgres": { "host": … },
//     postgres: [orders]                       "cache_redis":     { … },
//     redis: [cache, sessions]                 "sessions_redis":  { … }
//
// The model is valid by construction (every field required, no unknown key), so a missing or misspelt
// resource never reaches the service. The generated base hands BaseService each resource's settings by
// name (<Name>Base::resourcesOf); BaseService keeps each kind in a NamedResources and the generated base
// has a typed accessor per name (getOrdersPostgres(), getCacheRedis(), …).

#include <vector>

#include <boxpp/service/NamedSettings.hpp>
#include <settings/BaseSettings.hpp>
#include <settings/DbSettings.hpp>
#include <settings/HttpSettings.hpp>
#include <settings/RedisSettings.hpp>
#include <settings/RmqSettings.hpp>
#include <settings/TgBotSettings.hpp>
#include <settings/WsSettings.hpp>

namespace boxpp
{

/// What BaseService builds a service's resources from: the base settings and, per kind, each declared
/// resource's settings by name, in the spec's order.
struct ServiceResources
{
  std::shared_ptr<const BaseSettings> base;
  std::vector<NamedSettings<HttpSettings>> http;
  std::vector<NamedSettings<DbSettings>> mysql;
  std::vector<NamedSettings<DbSettings>> postgres;
  std::vector<NamedSettings<RedisSettings>> redis;
  std::vector<NamedSettings<RmqSettings>> rabbitmq;
  std::vector<NamedSettings<WsSettings>> websocket;
  std::vector<NamedSettings<TgBotSettings>> tgbot;
};

} // namespace boxpp
