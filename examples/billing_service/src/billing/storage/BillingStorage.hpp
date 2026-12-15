#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/storage/BillingTx.hpp"

#include <functional>
#include <optional>

#include <boxpp/service/databases/PostgresConnectionGuard.hpp>

namespace billing
{

/// The `billing` database: every unit of work borrows one pooled connection (billing's
/// `billingPostgres()`), runs on it and gives it back. write() wraps the work in one transaction,
/// committed only when it succeeds; read() runs it as it comes. The storage is hand-written
/// (boxpp's rule): its query functions read rows into the protocol's …Data models.
class BillingStorage
{
public:
  /// Lends a connection from the pool: empty when the pool isn't connected.
  using Lender = std::function<std::optional<boxpp::PostgresConnectionGuard>()>;

  explicit BillingStorage(Lender lender) noexcept;

  /// `work` in one transaction: committed when it returns a value, rolled back when it fails. Every
  /// statement waits at most 2 s for a lock (today's code waits forever; a request that can't get its
  /// row answers Unavailable instead).
  template<class T>
  Outcome<T> write(const std::function<Outcome<T>(BillingTx&)>& work) const noexcept;

  /// `work` on a connection, outside a transaction.
  template<class T>
  Outcome<T> read(const std::function<Outcome<T>(BillingTx&)>& work) const noexcept;

  /// The same, for work with no value.
  std::optional<BillingFailure> writeStatus(const std::function<std::optional<BillingFailure>(BillingTx&)>& work) const noexcept;

private:
  std::optional<boxpp::PostgresConnectionGuard> lend() const noexcept;

  Lender lender_;
};

} // namespace billing

#include "billing/storage/BillingStorage.tpp"
