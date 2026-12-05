#pragma once

#include <memory>
#include <optional>
#include <string>

namespace boxpp
{

/**
 * @brief Result type for RMQ endpoint handlers, analogous to HttpResult<T>.
 *
 * Strategy::ReplyTo  — publish the response to the exchange/routing-key defined
 *                      in the endpoint header macros (default).
 * Strategy::Publish  — override and publish to an explicit exchange/routingKey
 *                      supplied at construction time.
 *
 * Use RmqResult<T>::makeError() to signal a handler failure: the message is
 * nacked (not requeued) and nothing is published.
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
  explicit RmqResult(std::shared_ptr<T> model)
    : model_(std::move(model))
    , strategy_(Strategy::ReplyTo)
  {
  }

  // Success — response routed to explicit target (overrides endpoint header defaults)
  RmqResult(std::shared_ptr<T> model, std::string exchange, std::string routingKey)
    : model_(std::move(model))
    , strategy_(Strategy::Publish)
    , exchange_(std::move(exchange))
    , routingKey_(std::move(routingKey))
  {
  }

  // Error — message will be nacked
  static RmqResult<T> makeError(std::string error)
  {
    RmqResult<T> r;
    r.error_ = std::move(error);
    return r;
  }

  bool isError() const
  {
    return error_.has_value();
  }

  const std::optional<std::string>& getError() const
  {
    return error_;
  }

  std::shared_ptr<T> getModel() const
  {
    return model_;
  }

  Strategy getStrategy() const
  {
    return strategy_;
  }

  const std::string& getExchange() const
  {
    return exchange_;
  }

  const std::string& getRoutingKey() const
  {
    return routingKey_;
  }

private:
  RmqResult() = default;

  std::shared_ptr<T> model_;
  Strategy           strategy_ = Strategy::ReplyTo;
  std::string        exchange_;
  std::string        routingKey_;
  std::optional<std::string> error_;
};

/**
 * @brief The result of a handler without a `response:` — the message is acked
 * (ok()) or nacked without requeue (makeError()). Spelled boxpp::RmqAck.
 */
template<>
class RmqResult<void>
{
public:
  static RmqResult<void> ok()
  {
    return RmqResult<void>();
  }
  static RmqResult<void> makeError(std::string error)
  {
    RmqResult<void> r;
    r.error_ = std::move(error);
    return r;
  }
  bool isError() const
  {
    return error_.has_value();
  }
  const std::optional<std::string>& getError() const
  {
    return error_;
  }

private:
  RmqResult() = default;
  std::optional<std::string> error_;
};

using RmqAck = RmqResult<void>;

} // namespace boxpp
