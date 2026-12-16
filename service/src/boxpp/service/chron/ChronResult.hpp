#pragma once

#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace boxpp
{

/**
 * @brief What a scheduled (chron) job handler (BOXPP_CHRON) returns.
 *
 * A job reports success with ChronResult::ok() or failure with
 * ChronResult::error("reason"). On error the scheduler logs the job name and
 * the reason; the job remains scheduled and will run again on its next tick.
 *
 * Analogous to WsResult<T> and RmqResult<T>, but a job produces no response
 * model: it performs side effects (refresh caches, reconcile, …).
 */
class ChronResult
{
public:
  /// Success: nothing to report.
  static ChronResult ok() noexcept;

  /// ServiceError: the reason is logged by the scheduler.
  static ChronResult error(std::string reason) noexcept;

  /// Done: ok(); its failure: error() with the failure as the reason (boxpp::errorText).
  static ChronResult of(const ServiceResult<void>& outcome) noexcept;

  bool isError() const noexcept;

  const std::optional<std::string>& getError() const noexcept;

private:
  ChronResult() noexcept = default;

  explicit ChronResult(std::string reason) noexcept;

  std::optional<std::string> error_;
};

} // namespace boxpp
