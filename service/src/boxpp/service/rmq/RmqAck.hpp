#pragma once

#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace boxpp
{

template<typename Model>
class RmqResult;

/**
 * @brief What a RabbitMQ handler without a `response:` (BOXPP_RMQ) returns, spelled boxpp::RmqAck:
 * the message is acked (ok()), nacked (makeError()) or nacked and requeued (makeRetry(), for a
 * transient failure of an idempotent handler); of(outcome) / ofError(failure) answer a
 * boxpp::ServiceResult<void> / boxpp::ServiceError (Unavailable and BadGateway a retry, the rest an error). RmqResult<void>, so
 * a handler macro names the result of either kind of handler as RmqResult<Response>.
 */
template<>
class RmqResult<void>
{
public:
  static RmqResult<void> ok() noexcept;

  static RmqResult<void> makeError(std::string error) noexcept;

  static RmqResult<void> makeRetry(std::string error) noexcept;

  /// Done: ok(); its failure: ofError().
  static RmqResult<void> of(const ServiceResult<void>& outcome) noexcept;

  /// Unavailable and BadGateway are a retry (makeRetry), every other kind an error (makeError).
  static RmqResult<void> ofError(const ServiceError& failure) noexcept;

  bool isError() const noexcept;

  bool shouldRequeue() const noexcept;

  const std::optional<std::string>& getError() const noexcept;

private:
  RmqResult() noexcept = default;

  RmqResult(std::string error, bool requeue) noexcept;

  std::optional<std::string> error_;
  bool requeue_ = false;
};

using RmqAck = RmqResult<void>;

} // namespace boxpp
