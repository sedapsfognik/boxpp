#include <optional>
#include <string>
#include <utility>

#include <boxpp/service/Failures.hpp>
#include <boxpp/service/rmq/RmqAck.hpp>

namespace boxpp
{

RmqResult<void> RmqResult<void>::ok() noexcept
{
  return RmqResult<void>();
}

RmqResult<void> RmqResult<void>::makeError(std::string error) noexcept
{
  return RmqResult<void>(std::move(error), false);
}

RmqResult<void> RmqResult<void>::makeRetry(std::string error) noexcept
{
  return RmqResult<void>(std::move(error), true);
}

RmqResult<void> RmqResult<void>::of(const ServiceResult<void>& outcome) noexcept
{
  if (outcome.failure)
  {
    return failed(*outcome.failure);
  }

  return ok();
}

RmqResult<void> RmqResult<void>::failed(const Failure& failure) noexcept
{
  return failure.kind() == FailureKind::Unavailable ? makeRetry(failureText(failure)) : makeError(failureText(failure));
}

bool RmqResult<void>::isError() const noexcept
{
  return error_.has_value();
}

bool RmqResult<void>::shouldRequeue() const noexcept
{
  return requeue_;
}

const std::optional<std::string>& RmqResult<void>::getError() const noexcept
{
  return error_;
}

RmqResult<void>::RmqResult(std::string error, const bool requeue) noexcept : error_(std::move(error)), requeue_(requeue)
{
}

} // namespace boxpp
