#include <optional>
#include <string>
#include <utility>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/chron/ChronResult.hpp>

namespace boxpp
{

ChronResult ChronResult::ok() noexcept
{
  return ChronResult();
}

ChronResult ChronResult::error(std::string reason) noexcept
{
  return ChronResult(std::move(reason));
}

ChronResult ChronResult::of(const ServiceResult<void>& outcome) noexcept
{
  if (outcome.error)
  {
    return error(errorText(*outcome.error));
  }

  return ok();
}

bool ChronResult::isError() const noexcept
{
  return error_.has_value();
}

const std::optional<std::string>& ChronResult::getError() const noexcept
{
  return error_;
}

ChronResult::ChronResult(std::string reason) noexcept : error_(std::move(reason))
{
}

} // namespace boxpp
