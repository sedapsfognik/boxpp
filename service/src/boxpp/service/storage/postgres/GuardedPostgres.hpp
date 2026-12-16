#pragma once

// The one catch of sqlpp11 around a storage's PostgreSQL work: `work` runs inside a try, and what it
// throws becomes its StorageFailure (postgresFailure()). Every statement and every read of a result
// runs inside a `work`; nothing else in a storage catches sqlpp11.
//
//   return boxpp::guardedPostgres<std::vector<NoteData>>("postgres 'notes'",
//     [&] { return boxpp::modelsFrom<NoteDataValidator>(connection(select(…)), "notes"); });

#include <functional>

#include <boxpp/service/storage/StorageResult.hpp>

#include <string_view>

namespace boxpp
{

/// `work`'s answer, or the failure for what it threw. T may be void.
template<typename T>
StorageResult<T> guardedPostgres(std::string_view database, const std::function<StorageResult<T>()>& work) noexcept;

} // namespace boxpp

#include <boxpp/service/storage/postgres/GuardedPostgres.tpp>
