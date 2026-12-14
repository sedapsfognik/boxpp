#pragma once

#include <optional>
#include <string>

namespace boxpp
{

template<typename Model>
class RmqResult;

/**
 * @brief What a RabbitMQ handler without a `response:` (BOXPP_RMQ) returns, spelled boxpp::RmqAck:
 * the message is acked (ok()), nacked (makeError()) or nacked and requeued (makeRetry(), for a
 * transient failure of an idempotent handler). RmqResult<void>, so a handler macro names the
 * result of either kind of handler as RmqResult<Response>.
 */
template<>
class RmqResult<void>
{
public:
  static RmqResult<void> ok() noexcept;

  static RmqResult<void> makeError(std::string error) noexcept;

  static RmqResult<void> makeRetry(std::string error) noexcept;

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
