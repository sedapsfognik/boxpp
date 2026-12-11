#pragma once

#include <optional>
#include <string>
#include <utility>

namespace boxpp
{

/**
 * @brief Result type returned by scheduled (chron) job handlers.
 *
 * A job reports success with ChronResult::ok() or failure with
 * ChronResult::error("reason"). On error the scheduler logs the job name and
 * the reason; the job remains scheduled and will run again on its next tick.
 *
 * Analogous to WsResult<T>/RmqResult<T>, but chron jobs produce no response
 * model — they perform side effects (refresh caches, emit metrics, etc.).
 */
class ChronResult
{
public:
  // Success — nothing to report.
  static ChronResult ok() noexcept
  {
    return ChronResult();
  }

  // Failure — the reason is logged by the scheduler.
  static ChronResult error(std::string reason) noexcept
  {
    return ChronResult(std::move(reason));
  }

  bool isError() const noexcept
  {
    return error_.has_value();
  }

  const std::optional<std::string>& getError() const noexcept
  {
    return error_;
  }

private:
  ChronResult() = default;

  explicit ChronResult(std::string reason) noexcept : error_(std::move(reason))
  {
  }

  std::optional<std::string> error_;
};

} // namespace boxpp
