/// Integration tests: RedisHashWriter → Redis → RedisHashReader (redis-plus-plus)
///
/// Requires a Redis server at localhost:6379 (the Docker tester stage runs one).
/// Each test writes its data under a unique key and deletes it on teardown.

#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include <boxpp/adapters/redis/RedisHashReader.hpp>
#include <boxpp/adapters/redis/RedisHashWriter.hpp>
#include <gtest/gtest.h>

using namespace boxpp;

// =============================================================================
// Test fixture — one connection pool for the suite, per-test key cleanup
// =============================================================================

class RedisRoundtrip : public ::testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    const auto options = []
    {
      sw::redis::ConnectionOptions o;
      o.host            = "127.0.0.1";
      o.port            = 6379;
      o.connect_timeout = std::chrono::seconds(2);
      return o;
    }();

    shared_ = std::make_unique<sw::redis::Redis>(options);
  }

  static void TearDownTestSuite()
  {
    shared_.reset();
  }

  void SetUp() override
  {
    // Use the test name as a unique key so parallel runs don't collide.
    key_ = "boxpp_test:" + std::string(::testing::UnitTest::GetInstance()->current_test_info()->name());
    redis_.del(key_); // a leftover from a previous run
  }

  void TearDown() override
  {
    redis_.del(key_);
  }

  /// Convenience: create a writer pre-aimed at this test's key.
  RedisHashWriter writer()
  {
    return RedisHashWriter(redis_, key_);
  }

  /// Convenience: create a reader that performs HGETALL on this test's key.
  RedisHashReader reader()
  {
    return RedisHashReader(redis_, key_);
  }

  static inline std::unique_ptr<sw::redis::Redis> shared_;

  sw::redis::Redis& redis_ = *shared_;
  std::string key_;
};

// =============================================================================
// int64
// =============================================================================

TEST_F(RedisRoundtrip, Int64Positive)
{
  auto w = writer();
  ASSERT_FALSE(w.setInt64Field("v", 123456789LL).has_value());
  w.commit();

  const auto r = reader();
  std::optional<int64_t> val;
  EXPECT_FALSE(r.getInt64Field("v", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, 123456789LL);
}

TEST_F(RedisRoundtrip, Int64Negative)
{
  auto w = writer();
  ASSERT_FALSE(w.setInt64Field("v", -42LL).has_value());
  w.commit();

  const auto r = reader();
  std::optional<int64_t> val;
  EXPECT_FALSE(r.getInt64Field("v", val).has_value());
  EXPECT_EQ(*val, -42LL);
}

// =============================================================================
// uint64
// =============================================================================

TEST_F(RedisRoundtrip, UInt64Max)
{
  auto w = writer();
  ASSERT_FALSE(w.setUInt64Field("v", std::numeric_limits<uint64_t>::max()).has_value());
  w.commit();

  const auto r = reader();
  std::optional<uint64_t> val;
  EXPECT_FALSE(r.getUInt64Field("v", val).has_value());
  EXPECT_EQ(*val, std::numeric_limits<uint64_t>::max());
}

// =============================================================================
// String
// =============================================================================

TEST_F(RedisRoundtrip, String)
{
  auto w = writer();
  ASSERT_FALSE(w.setStringField("name", "Alice").has_value());
  w.commit();

  const auto r = reader();
  std::optional<std::string> val;
  EXPECT_FALSE(r.getStringField("name", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, "Alice");
}

TEST_F(RedisRoundtrip, StringEmpty)
{
  auto w = writer();
  ASSERT_FALSE(w.setStringField("name", "").has_value());
  w.commit();

  const auto r = reader();
  std::optional<std::string> val;
  EXPECT_FALSE(r.getStringField("name", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, "");
}

TEST_F(RedisRoundtrip, StringEmptyIsStoredAsIs)
{
  auto w = writer();
  w.setStringField("name", "");
  w.commit();
  const auto stored = redis_.hget(key_, "name");
  ASSERT_TRUE(stored);
  EXPECT_EQ(*stored, "");
}

TEST_F(RedisRoundtrip, LegacyEmptyStringSentinelReadsAsEmpty)
{
  // what the cpp_redis-based writer stored for ""
  redis_.hset(key_, "name", "\x01");
  const auto r = reader();
  std::optional<std::string> val;
  EXPECT_FALSE(r.getStringField("name", val).has_value());
  EXPECT_EQ(val, std::optional<std::string>(""));
}

// =============================================================================
// Bool
// =============================================================================

TEST_F(RedisRoundtrip, BoolTrue)
{
  auto w = writer();
  ASSERT_FALSE(w.setBoolField("flag", true).has_value());
  w.commit();

  const auto r = reader();
  std::optional<bool> val;
  EXPECT_FALSE(r.getBoolField("flag", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_TRUE(*val);
}

TEST_F(RedisRoundtrip, BoolFalse)
{
  auto w = writer();
  ASSERT_FALSE(w.setBoolField("flag", false).has_value());
  w.commit();

  const auto r = reader();
  std::optional<bool> val;
  EXPECT_FALSE(r.getBoolField("flag", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_FALSE(*val);
}

// =============================================================================
// double / float
// =============================================================================

TEST_F(RedisRoundtrip, F64)
{
  auto w = writer();
  ASSERT_FALSE(w.setF64Field("percent", 0.75).has_value());
  w.commit();

  const auto r = reader();
  std::optional<double> val;
  EXPECT_FALSE(r.getF64Field("percent", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_NEAR(*val, 0.75, 1e-6);
}

TEST_F(RedisRoundtrip, F32)
{
  auto w = writer();
  ASSERT_FALSE(w.setF32Field("ratio", 1.5f).has_value());
  w.commit();

  const auto r = reader();
  std::optional<float> val;
  EXPECT_FALSE(r.getF32Field("ratio", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_NEAR(*val, 1.5f, 1e-5f);
}

// =============================================================================
// Multiple fields in one hash
// =============================================================================

TEST_F(RedisRoundtrip, MultipleFields)
{
  auto w = writer();
  w.setInt64Field("player_id", 99LL);
  w.setStringField("name", "Bob");
  w.setF64Field("percent", 0.42);
  w.setBoolField("active", true);
  w.commit();

  const auto r = reader();

  std::optional<int64_t> id;
  std::optional<std::string> name;
  std::optional<double> pct;
  std::optional<bool> active;

  EXPECT_FALSE(r.getInt64Field("player_id", id).has_value());
  EXPECT_FALSE(r.getStringField("name", name).has_value());
  EXPECT_FALSE(r.getF64Field("percent", pct).has_value());
  EXPECT_FALSE(r.getBoolField("active", active).has_value());

  EXPECT_EQ(*id, 99LL);
  EXPECT_EQ(*name, "Bob");
  EXPECT_NEAR(*pct, 0.42, 1e-6);
  EXPECT_TRUE(*active);
}

// =============================================================================
// Missing key — reader should report connectionError for every field
// =============================================================================

TEST_F(RedisRoundtrip, MissingKeyReturnsError)
{
  // Do NOT write anything — key doesn't exist in Redis.
  const auto r = reader();

  std::optional<int64_t> val;
  const std::optional<std::string> err = r.getInt64Field("v", val);
  EXPECT_TRUE(err.has_value()) << "Expected an error for missing key";
}

// =============================================================================
// getMimeType
// =============================================================================

TEST_F(RedisRoundtrip, MimeType)
{
  auto w = writer();
  EXPECT_EQ(w.getMimeType(), "application/x-redis-hash");

  w.setStringField("x", "y");
  w.commit();

  const auto r = reader();
  EXPECT_EQ(r.getMimeType(), "application/x-redis-hash");
}

// =============================================================================
// Unreachable server — the reader reports an error instead of throwing
// =============================================================================

TEST(RedisHashReaderUnreachable, ReportsTheErrorOnEveryRead)
{
  const auto options = []
  {
    sw::redis::ConnectionOptions o;
    o.host            = "127.0.0.1";
    o.port            = 1; // nothing listens there
    o.connect_timeout = std::chrono::milliseconds(200);
    return o;
  }();

  sw::redis::Redis unreachable(options);

  const RedisHashReader r(unreachable, "boxpp_test:unreachable");
  std::optional<int64_t> val;
  const std::optional<std::string> error = r.getInt64Field("v", val);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error->find("HGETALL boxpp_test:unreachable failed"), std::string::npos) << *error;
}
