#pragma once

// A storage's connections, borrowed: lentConnection() takes one from a pool's lender, and
// onLentConnection() runs one read or statement on it, outside a transaction (a transaction is a
// SqlTransaction, begun on a lent connection; SqlTransaction::outside() is the same without BEGIN).
//
//   const boxpp::PostgresConnectionGuard::Lender notes = [&service] { return service.getNotesPostgres().acquireConnection(); };
//   return boxpp::onLentConnection<std::optional<NoteData>>("postgres 'notes'", notes,
//     [&](sqlpp::postgresql::connection& connection) { return boxpp::firstModel<NoteDataValidator>(connection(select(…)), "notes"); });

#include <functional>

#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/postgres/PostgresConnectionGuard.hpp>

#include <string_view>

namespace boxpp
{

/// A connection `lend` lends, of the database `database` names ("postgres 'notes'"): Unavailable, "<database>
/// is not connected" (notConnected()), when it lends none or there is no lender. What lending throws (a
/// pool that opens its connections with sqlpp11, the ledger tests') is its StorageError
/// (guardedPostgres).
StorageResult<PostgresConnectionGuard> lentConnection(std::string_view database, const PostgresConnectionGuard::Lender& lend) noexcept;

/// `query` on a connection `lend` lends, guarded (guardedPostgres): its answer, or the failure for no
/// connection or for what it threw. T may be void (a statement with no value). The connection goes back
/// to its pool when the call returns.
template<typename T>
StorageResult<T> onLentConnection(std::string_view database,
                                  const PostgresConnectionGuard::Lender& lend,
                                  const std::function<StorageResult<T>(sqlpp::postgresql::connection&)>& query) noexcept;

} // namespace boxpp

#include <boxpp/service/storage/postgres/LentConnection.tpp>
