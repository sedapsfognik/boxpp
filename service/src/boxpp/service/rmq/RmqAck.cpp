#include <optional>
#include <string>
#include <utility>

#include <boxpp/service/ServiceErrors.hpp>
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
  if (outcome.error)
  {
    return ofError(*outcome.error);
  }

  return ok();
}

RmqResult<void> RmqResult<void>::ofError(const ServiceError& failure) noexcept
{
  return failure.type() == ServiceErrorType::Unavailable || failure.type() == ServiceErrorType::BadGateway ? makeRetry(errorText(failure))
                                                                                                           : makeError(errorText(failure));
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
