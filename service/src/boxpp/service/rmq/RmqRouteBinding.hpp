#pragma once

#include <vector>

#include <boxpp/service/rmq/RmqQueueDef.hpp>
#include <boxpp/service/rmq/RmqRoute.hpp>

namespace boxpp
{

class BaseService;

/// Called by the generated setupRmqRoutes(), after RabbitMQ is connected: declares and binds every
/// queue, declares the exchange of every response, and consumes each queue with one consumer that
/// picks a message's route by the queue's family field (RmqDispatch.hpp). A message without a
/// route is nacked.
void bindRmqRoutes(BaseService& service, const std::vector<RmqRoute>& routes, const std::vector<RmqQueueDef>& queues) noexcept;

} // namespace boxpp
