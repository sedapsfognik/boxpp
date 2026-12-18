#pragma once

#include "generated/cpp/boxpp/ServiceError.hpp"

#include <optional>
#include <string>

#include <boxpp/service/outbox/OutboxWriter.hpp>

namespace boxpp
{

/// A RabbitMQ connection's publishes, at least once (docs/proposals/OUTBOX.md): what
/// `tx.atLeastOnce(getEventsRmq())` returns. publish() takes what RmqClient::publish takes and writes the
/// message in the transaction instead of sending it; boxpp publishes it after the commit
/// (RmqOutboxSender) and again until RabbitMQ takes it.
class RmqAtLeastOnce
{
public:
  /// The publishes of the connection `connection` (its resources.rabbitmq name), written through `writer`
  /// with the ordering key, if any.
  RmqAtLeastOnce(OutboxWriter& writer, std::string connection, std::optional<std::string> orderingKey) noexcept;

  /// Writes the publish (persistent, as RmqClient::publish's default); why it couldn't, otherwise.
  std::optional<ServiceError> publish(const std::string& exchange, const std::string& routingKey, const std::string& message) const noexcept;

  /// The client a publish names: "rmq/<connection>".
  static std::string clientOf(const std::string& connection) noexcept;

private:
  OutboxWriter& writer_;
  const std::string connection_;
  const std::optional<std::string> orderingKey_;
};

} // namespace boxpp
