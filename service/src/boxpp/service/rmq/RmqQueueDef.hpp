#pragma once

#include <string>
#include <utility>
#include <vector>

namespace boxpp
{

/// A queue the service consumes (`rmq/<connection>/<queue>` in its spec): where it is declared, how
/// it is bound, and which body field tells its messages apart (empty: it takes one message). The
/// generated setupRmqRoutes() lists them for bindRmqRoutes (RmqRouteBinding.hpp).
struct RmqQueueDef
{
  std::string connection; ///< resources.rabbitmq name
  std::string queue;
  std::string field;                                         ///< the family's field; empty for a one-message queue
  std::vector<std::pair<std::string, std::string>> bindings; ///< (exchange, routing key — wildcards allowed)
};

} // namespace boxpp
