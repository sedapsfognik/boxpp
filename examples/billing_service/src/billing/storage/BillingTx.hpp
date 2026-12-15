#pragma once

#include "billing/core/Outcome.hpp"

#include <functional>
#include <optional>
#include <string>

#include <sqlpp11/postgresql/connection.h>

namespace billing
{

/// One PostgreSQL connection of the `billing` database, borrowed for one unit of work: inside a
/// transaction when BillingStorage::write() runs it, on its own when read() does. Every query
/// function (billing/storage/*Rows, Outboxes, …) takes one; none keeps it.
class BillingTx
{
public:
  explicit BillingTx(sqlpp::postgresql::connection& connection) noexcept;

  sqlpp::postgresql::connection& connection() noexcept;

  /// `work`, which runs sqlpp11 (it throws), with what it throws turned into a BillingFailure: Unavailable for
  /// a broken connection or a dead transaction (a deadlock, a lock timeout), Internal for the rest.
  /// The one place billing catches sqlpp11.
  std::optional<BillingFailure> guarded(const std::function<std::optional<BillingFailure>()>& work) noexcept;

  /// The same for raw SQL (BEGIN, COMMIT, a lock timeout).
  std::optional<BillingFailure> execute(const std::string& sql) noexcept;

private:
  sqlpp::postgresql::connection& connection_;
};

} // namespace billing
