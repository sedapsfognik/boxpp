#pragma once

#include <memory>
#include <optional>
#include <string>

namespace boxpp
{

/**
 * @brief Result type for RMQ endpoint handlers, (an HTTP handler answers its endpoint's generated Result).
 *
 * Strategy::ReplyTo  — publish the response to the exchange/routing-key defined
 *                      in the endpoint header macros (default).
 * Strategy::Publish  — override and publish to an explicit exchange/routingKey
 *                      supplied at construction time.
 *
 * Use RmqResult<T>::makeError() to signal a handler failure: the message is
 * nacked (not requeued) and nothing is published. makeRetry() is for a transient
 * failure (a database that is down or busy): the message is nacked and requeued,
 * so it comes back — only for a handler whose effect is idempotent.
 */
template<typename T>
class RmqResult
{
public:
  enum class Strategy
  {
    ReplyTo, // Use BOXPP_ENDPOINT_*_RESPONSE_EXCHANGE / _RESPONSE_ROUTING_KEY
    Publish  // Use exchange/routingKey supplied to this result
  };

  // Success — response routed via endpoint-header defaults
  explicit RmqResult(std::shared_ptr<T> model) noexcept : model_(std::move(model)), strategy_(Strategy::ReplyTo)
  {
  }

  // Success — response routed to explicit target (overrides endpoint header defaults)
  RmqResult(std::shared_ptr<T> model, std::string exchange, std::string routingKey) noexcept
    : model_(std::move(model))
    , strategy_(Strategy::Publish)
    , exchange_(std::move(exchange))
    , routingKey_(std::move(routingKey))
  {
  }

  // Error — message will be nacked
  static RmqResult<T> makeError(std::string error) noexcept
  {
    return RmqResult<T>(std::move(error), false);
  }

  // Transient error — message will be nacked and requeued
  static RmqResult<T> makeRetry(std::string error) noexcept
  {
    return RmqResult<T>(std::move(error), true);
  }

  bool isError() const noexcept
  {
    return error_.has_value();
  }

  bool shouldRequeue() const noexcept
  {
    return requeue_;
  }

  const std::optional<std::string>& getError() const noexcept
  {
    return error_;
  }

  std::shared_ptr<T> getModel() const noexcept
  {
    return model_;
  }

  Strategy getStrategy() const noexcept
  {
    return strategy_;
  }

  const std::string& getExchange() const noexcept
  {
    return exchange_;
  }

  const std::string& getRoutingKey() const noexcept
  {
    return routingKey_;
  }

private:
  RmqResult() = default;

  // Error — nacked, and requeued when requeue is set
  RmqResult(std::string error, bool requeue) noexcept : error_(std::move(error)), requeue_(requeue)
  {
  }

  std::shared_ptr<T> model_;
  Strategy strategy_ = Strategy::ReplyTo;
  std::string exchange_;
  std::string routingKey_;
  std::optional<std::string> error_;
  bool requeue_ = false;
};

/**
 * @brief The result of a handler without a `response:` — the message is acked
 * (ok()), nacked (makeError()) or nacked and requeued (makeRetry()). Spelled boxpp::RmqAck.
 */
template<>
class RmqResult<void>
{
public:
  static RmqResult<void> ok() noexcept
  {
    return RmqResult<void>();
  }

  static RmqResult<void> makeError(std::string error) noexcept
  {
    return RmqResult<void>(std::move(error), false);
  }

  static RmqResult<void> makeRetry(std::string error) noexcept
  {
    return RmqResult<void>(std::move(error), true);
  }

  bool isError() const noexcept
  {
    return error_.has_value();
  }

  bool shouldRequeue() const noexcept
  {
    return requeue_;
  }

  const std::optional<std::string>& getError() const noexcept
  {
    return error_;
  }

private:
  RmqResult() = default;

  RmqResult(std::string error, bool requeue) noexcept : error_(std::move(error)), requeue_(requeue)
  {
  }

  std::optional<std::string> error_;
  bool requeue_ = false;
};

using RmqAck = RmqResult<void>;

} // namespace boxpp
