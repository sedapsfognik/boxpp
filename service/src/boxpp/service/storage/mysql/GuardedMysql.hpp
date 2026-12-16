#pragma once

// The one catch of sqlpp11's MySQL connector around a storage's MySQL work: `work` runs inside a try, and
// what it throws becomes its StorageFailure (mysqlFailure()).
//
//   std::optional<boxpp::MysqlConnectionGuard> audit = service.auditMysql().acquireConnection();
//   if (!audit) { return boxpp::StorageResult<void>::fail(boxpp::notConnected("mysql 'audit'")); }
//   return boxpp::guardedMysql<void>("mysql 'audit'", **audit,
//     [&] { (**audit)(insert_into(…)); return boxpp::StorageResult<void>::of(); });

#include <functional>

#include <boxpp/service/storage/StorageResult.hpp>
#include <sqlpp11/mysql/connection.h>

#include <string_view>

namespace boxpp
{

/// `work`'s answer, or the failure for what it threw on `connection` (the one `work` uses). T may be
/// void.
template<typename T>
StorageResult<T> guardedMysql(std::string_view database, sqlpp::mysql::connection& connection, const std::function<StorageResult<T>()>& work) noexcept;

} // namespace boxpp

#include <boxpp/service/storage/mysql/GuardedMysql.tpp>
