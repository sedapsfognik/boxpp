#pragma once

#include "generated/cpp/boxpp/Delivery.hpp"
#include "generated/cpp/boxpp/OutboxCallData.hpp"

#include <string>

namespace boxpp
{

/// Sends the at-least-once calls one client wrote (docs/proposals/OUTBOX.md): a generated
/// <Service><Server>Delivery over the service's client (its verdicts too, for a server whose 2xx carries
/// refusals), or boxpp::RmqOutboxSender for a RabbitMQ connection. Auth is the client's, applied here, at
/// send time: the stored call carries no secret.
class OutboxSender
{
public:
  virtual ~OutboxSender() noexcept = default;

  /// The client the calls name: "<Service>/<server>", or "rmq/<connection>".
  virtual std::string client() const noexcept = 0;

  /// Sends the call once, and says what became of it.
  virtual Delivery send(const OutboxCallData& call) const noexcept = 0;
};

} // namespace boxpp
