#pragma once

// The one catch of redis++ around a storage's Redis work: `work` runs inside a try, and what it throws
// becomes its StorageFailure (redisFailure()).
//
//   return boxpp::guardedRedis<CounterData>("redis 'cache'",
//     [&] { return counterFrom(service.cacheRedis().getClient().incr(key)); });

#include <functional>

#include <boxpp/service/storage/StorageResult.hpp>

#include <string_view>

namespace boxpp
{

/// `work`'s answer, or the failure for what it threw. T may be void.
template<typename T>
StorageResult<T> guardedRedis(std::string_view store, const std::function<StorageResult<T>()>& work) noexcept;

} // namespace boxpp

#include <boxpp/service/storage/redis/GuardedRedis.tpp>
