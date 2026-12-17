// What each Redis failure becomes: every kind redis++ throws (redisError), and guardedRedis against
// the Redis the Docker tester stage runs at 127.0.0.1:6379 (as adapters/redis/RedisHashRoundtripTest.cpp)
// and against a port nothing listens on.

#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>

#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/redis/GuardedRedis.hpp>
#include <boxpp/service/storage/redis/RedisErrors.hpp>
#include <gtest/gtest.h>
#include <sw/redis++/redis++.h>

#include <string_view>

namespace
{

constexpr std::string_view store = "redis 'test'";

// A client of the Redis at 127.0.0.1:`port`, giving up on a connection after 200 ms.
sw::redis::Redis redisAt(const std::int32_t port)
{
  sw::redis::ConnectionOptions options;
  options.host            = "127.0.0.1";
  options.port            = port; // int: redis++'s
  options.connect_timeout = std::chrono::milliseconds(200);
  options.socket_timeout  = std::chrono::milliseconds(200);
  return sw::redis::Redis(options);
}

} // namespace

TEST(RedisError, EachKindOfErrorHasItsFault)
{
  EXPECT_EQ(boxpp::redisError(store, sw::redis::ReplyError("WRONGTYPE")).type(), boxpp::StorageErrorType::Rejected);
  EXPECT_EQ(boxpp::redisError(store, sw::redis::WatchError()).type(), boxpp::StorageErrorType::Retryable);
  EXPECT_EQ(boxpp::redisError(store, sw::redis::IoError("refused")).type(), boxpp::StorageErrorType::Unavailable);
  EXPECT_EQ(boxpp::redisError(store, sw::redis::TimeoutError("slow")).type(), boxpp::StorageErrorType::Unavailable);
  EXPECT_EQ(boxpp::redisError(store, sw::redis::ClosedError("closed")).type(), boxpp::StorageErrorType::Unavailable);
  EXPECT_EQ(boxpp::redisError(store, sw::redis::ProtoError("garbled")).type(), boxpp::StorageErrorType::Unavailable);
  EXPECT_EQ(boxpp::redisError(store, std::runtime_error("anything")).type(), boxpp::StorageErrorType::Unavailable);
  EXPECT_EQ(boxpp::redisError(store, sw::redis::ReplyError("WRONGTYPE")).message(), "redis 'test': WRONGTYPE");
}

TEST(GuardedRedis, AnAnswerPassesThrough)
{
  sw::redis::Redis redis = redisAt(6379);
  const std::string key  = "boxpp_test:guarded_redis_answer";
  redis.del(key);

  const boxpp::StorageResult<std::int64_t> counted = boxpp::guardedRedis<std::int64_t>(store,
                                                                                       [&redis, &key]
                                                                                       {
                                                                                         return boxpp::StorageResult<std::int64_t>::of(redis.incr(key));
                                                                                       });

  redis.del(key);
  ASSERT_TRUE(counted.ok());
  EXPECT_EQ(*counted.value, 1);
}

TEST(GuardedRedis, ACommandOnTheWrongTypeIsRejected)
{
  sw::redis::Redis redis = redisAt(6379);
  const std::string key  = "boxpp_test:guarded_redis_wrong_type";
  redis.set(key, "text");

  const boxpp::StorageResult<void> pushed = boxpp::guardedRedis<void>(store,
                                                                      [&redis, &key]
                                                                      {
                                                                        redis.lpush(key, "item");
                                                                        return boxpp::StorageResult<void>::of();
                                                                      });

  redis.del(key);
  ASSERT_FALSE(pushed.ok());
  EXPECT_EQ(boxpp::errorOf(pushed).type(), boxpp::StorageErrorType::Rejected) << boxpp::errorOf(pushed).message();
}

TEST(GuardedRedis, AnUnreachableServerIsFailed)
{
  sw::redis::Redis nowhere = redisAt(1);

  const boxpp::StorageResult<void> pinged = boxpp::guardedRedis<void>(store,
                                                                      [&nowhere]
                                                                      {
                                                                        nowhere.ping();
                                                                        return boxpp::StorageResult<void>::of();
                                                                      });

  ASSERT_FALSE(pinged.ok());
  EXPECT_EQ(boxpp::errorOf(pinged).type(), boxpp::StorageErrorType::Unavailable) << boxpp::errorOf(pinged).message();
}
