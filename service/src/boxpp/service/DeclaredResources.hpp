#pragma once

// Named resources: a service talks to any number of HTTP servers, MySQL and
// PostgreSQL databases, Redis instances, RabbitMQ connections, WebSocket
// servers and Telegram bots, each known by a name.
//
// The service spec declares the names (its `resources:` block); the settings
// file has one entry per declared name, in a list per kind:
//
//   # spec/service/OrdersService.yaml        // settings.json
//   resources:                                 "postgres": [ { "name": "orders", "host": … } ],
//     postgres: [orders]                       "redis":    [ { "name": "cache", … },
//     redis: [cache, sessions]                              { "name": "sessions", … } ]
//
// The generated service gets a typed accessor per name (ordersPostgres(),
// cacheRedis(), …); BaseService::getPostgres("orders") is the same thing by
// name. Every declared resource must be configured and every configured one
// declared: the generated base's validate() refuses the settings otherwise
// (BaseService::settingsProblems, checkResourceNames in ResourceNames.hpp), before the
// service is built. BaseService keeps each kind in a NamedResources.

#include <string>
#include <vector>

namespace boxpp
{

/// The names a service declares in its spec's `resources:` block, per kind.
/// Generated into every service (`<Service>::declaredResources()`).
struct DeclaredResources
{
  std::vector<std::string> http;
  std::vector<std::string> mysql;
  std::vector<std::string> postgres;
  std::vector<std::string> redis;
  std::vector<std::string> rabbitmq;
  std::vector<std::string> websocket;
  std::vector<std::string> tgbot;
  /// The services it calls (`resources.clients`); the generated base builds their clients.
  std::vector<std::string> clients;
};

} // namespace boxpp
