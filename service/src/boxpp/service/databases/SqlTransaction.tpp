#pragma once

#include <utility>

#include <boxpp/service/databases/SqlTransaction.hpp>
#include <boxpp/service/storage/postgres/GuardedPostgres.hpp>

namespace boxpp
{

template<typename T, typename Work>
StorageResult<T> SqlTransaction::run(const Work& work) const noexcept
{
  return guardedPostgres<T>(database_, work);
}

template<typename Client>
typename Client::AtLeastOnce SqlTransaction::atLeastOnce(const Client& /*client*/, std::optional<std::string> orderingKey) noexcept
{
  // The form is the client's type's: a call names its client, never the client's settings.
  return typename Client::AtLeastOnce(*this, std::move(orderingKey));
}

} // namespace boxpp
