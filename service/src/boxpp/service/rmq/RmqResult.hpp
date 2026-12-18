#pragma once

#include <memory>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace boxpp
{

/**
 * @brief What a RabbitMQ handler with a `response:` (BOXPP_RMQ) returns: the response model, or an
 * error.
 *
 * Strategy::ReplyTo publishes the response to the exchange and routing key of the endpoint's
 * `response:` (the default); Strategy::Publish to the exchange and routing key given to the result.
 *
 * makeError() is a handler failure: the message is nacked (not requeued) and nothing is published.
 * makeRetry() is a transient failure (a database that is down or busy): the message is nacked and
 * requeued, so it comes back. Only for a handler whose effect is idempotent.
 *
 * of(outcome) and ofError(failure) answer a boxpp::ServiceResult / boxpp::ServiceError: an Unavailable failure
 * (our storage) or a BadGateway one (a service we depend on) is a retry, every other kind an error.
 *
 * A handler without a `response:` returns RmqResult<void>, spelled RmqAck (RmqAck.hpp).
 */
template<typename Model>
class RmqResult
{
public:
  enum class Strategy
  {
    ReplyTo, ///< the exchange and routing key of the endpoint's `response:`
    Publish  ///< the exchange and routing key given to this result
  };

  /// Success: the response goes where the endpoint's `response:` says.
  explicit RmqResult(std::shared_ptr<Model> model) noexcept;

  /// Success: the response goes to `exchange` with `routingKey` instead.
  RmqResult(std::shared_ptr<Model> model, std::string exchange, std::string routingKey) noexcept;

  /// Error: the message is nacked.
  static RmqResult<Model> makeError(std::string error) noexcept;

  /// Transient error: the message is nacked and requeued.
  static RmqResult<Model> makeRetry(std::string error) noexcept;

  /// The outcome of the handler's operation: its value as the response, its failure as ofError()
  /// answers it.
  static RmqResult<Model> of(const ServiceResult<Model>& outcome) noexcept;

  /// A failure: Unavailable and BadGateway are a retry (makeRetry), every other kind an error (makeError).
  static RmqResult<Model> ofError(const ServiceError& failure) noexcept;

  bool isError() const noexcept;

  bool shouldRequeue() const noexcept;

  const std::optional<std::string>& getError() const noexcept;

  std::shared_ptr<Model> getModel() const noexcept;

  Strategy getStrategy() const noexcept;

  const std::string& getExchange() const noexcept;

  const std::string& getRoutingKey() const noexcept;

private:
  /// Error: nacked, and requeued when `requeue` is set.
  RmqResult(std::string error, bool requeue) noexcept;

  std::shared_ptr<Model> model_;
  Strategy strategy_ = Strategy::ReplyTo;
  std::string exchange_;
  std::string routingKey_;
  std::optional<std::string> error_;
  bool requeue_ = false;
};

} // namespace boxpp

#include <boxpp/service/rmq/RmqAck.hpp>
#include <boxpp/service/rmq/RmqResult.tpp>
