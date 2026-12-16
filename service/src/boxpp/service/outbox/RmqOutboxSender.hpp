#pragma once

#include <string>

#include <boxpp/service/outbox/OutboxSender.hpp>

namespace boxpp
{

class BaseService;

/// Publishes the at-least-once publishes of one RabbitMQ connection (RmqAtLeastOnce) through the
/// service's client of it, looked up per call (it exists only once start() created it). A publish
/// RabbitMQ doesn't take is retried; RabbitMQ never refuses one.
class RmqOutboxSender final : public OutboxSender
{
public:
  /// The connection `connection` (a resources.rabbitmq name) of `service`, which outlives the sender.
  RmqOutboxSender(const BaseService& service, std::string connection) noexcept;

  std::string client() const noexcept override;
  Delivery send(const OutboxCallData& call) const noexcept override;

private:
  const BaseService& service_;
  const std::string connection_;
};

} // namespace boxpp
