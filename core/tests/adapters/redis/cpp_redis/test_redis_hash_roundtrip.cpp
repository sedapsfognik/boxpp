/// Integration tests: RedisHashWriter → Redis → RedisHashReader
///
/// Requires a Redis server at localhost:6379.
/// Each test writes its data under a unique key and deletes it on teardown.

#include <boxpp/adapters/redis/cpp_redis/redis_hash_reader.hpp>
#include <boxpp/adapters/redis/cpp_redis/redis_hash_writer.hpp>
#include <gtest/gtest.h>

#include <cmath>
#include <memory>
#include <optional>
#include <string>

using namespace boxpp;

// =============================================================================
// Test fixture — shared connected client, per-test key cleanup
// =============================================================================

class RedisRoundtrip : public ::testing::Test {
protected:
  // One connection for the whole suite. Connecting and disconnecting per test
  // made the socket fd get reused while tacopie's process-wide io_service still
  // tracked the previous socket, which intermittently left a reply unread and
  // sync_commit() waiting forever.
  static inline std::unique_ptr<cpp_redis::client> shared_;

  static void SetUpTestSuite() {
    shared_ = std::make_unique<cpp_redis::client>();
    shared_->connect("127.0.0.1", 6379,
                     [](const std::string &host, std::size_t port,
                        cpp_redis::connect_state status) {
                       if (status == cpp_redis::connect_state::dropped)
                         ADD_FAILURE() << "Redis connection dropped (" << host
                                       << ":" << port << ")";
                     });
  }

  static void TearDownTestSuite() {
    if (shared_ && shared_->is_connected())
      shared_->disconnect(true);
    shared_.reset();
  }

  cpp_redis::client &client = *shared_;
  std::string key;

  void SetUp() override {
    // Use the test name as a unique key so parallel runs don't collide.
    key = "boxpp_test:" +
          std::string(
              ::testing::UnitTest::GetInstance()->current_test_info()->name());

    // Clean up any leftover key from a previous run.
    client.del({key});
    client.sync_commit();
  }

  void TearDown() override {
    client.del({key});
    client.sync_commit();
  }

  /// Convenience: create a writer pre-aimed at this test's key.
  RedisHashWriter writer() { return RedisHashWriter(client, key); }

  /// Convenience: create a reader that performs HGETALL on this test's key.
  RedisHashReader reader() { return RedisHashReader(client, key); }
};

// =============================================================================
// int64
// =============================================================================

TEST_F(RedisRoundtrip, Int64Positive) {
  auto w = writer();
  ASSERT_FALSE(w.setInt64Field("v", 123456789LL).has_value());
  w.commit();

  auto r = reader();
  std::optional<int64_t> val;
  EXPECT_FALSE(r.getInt64Field("v", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, 123456789LL);
}

TEST_F(RedisRoundtrip, Int64Negative) {
  auto w = writer();
  ASSERT_FALSE(w.setInt64Field("v", -42LL).has_value());
  w.commit();

  auto r = reader();
  std::optional<int64_t> val;
  EXPECT_FALSE(r.getInt64Field("v", val).has_value());
  EXPECT_EQ(*val, -42LL);
}

// =============================================================================
// uint64
// =============================================================================

TEST_F(RedisRoundtrip, UInt64Max) {
  auto w = writer();
  ASSERT_FALSE(
      w.setUInt64Field("v", std::numeric_limits<uint64_t>::max()).has_value());
  w.commit();

  auto r = reader();
  std::optional<uint64_t> val;
  EXPECT_FALSE(r.getUInt64Field("v", val).has_value());
  EXPECT_EQ(*val, std::numeric_limits<uint64_t>::max());
}

// =============================================================================
// String
// =============================================================================

TEST_F(RedisRoundtrip, String) {
  auto w = writer();
  ASSERT_FALSE(w.setStringField("name", "Alice").has_value());
  w.commit();

  auto r = reader();
  std::optional<std::string> val;
  EXPECT_FALSE(r.getStringField("name", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, "Alice");
}

TEST_F(RedisRoundtrip, StringEmpty) {
  auto w = writer();
  ASSERT_FALSE(w.setStringField("name", "").has_value());
  w.commit();

  auto r = reader();
  std::optional<std::string> val;
  EXPECT_FALSE(r.getStringField("name", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, "");
}

// =============================================================================
// Bool
// =============================================================================

TEST_F(RedisRoundtrip, BoolTrue) {
  auto w = writer();
  ASSERT_FALSE(w.setBoolField("flag", true).has_value());
  w.commit();

  auto r = reader();
  std::optional<bool> val;
  EXPECT_FALSE(r.getBoolField("flag", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_TRUE(*val);
}

TEST_F(RedisRoundtrip, BoolFalse) {
  auto w = writer();
  ASSERT_FALSE(w.setBoolField("flag", false).has_value());
  w.commit();

  auto r = reader();
  std::optional<bool> val;
  EXPECT_FALSE(r.getBoolField("flag", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_FALSE(*val);
}

// =============================================================================
// double / float
// =============================================================================

TEST_F(RedisRoundtrip, F64) {
  auto w = writer();
  ASSERT_FALSE(w.setF64Field("percent", 0.75).has_value());
  w.commit();

  auto r = reader();
  std::optional<double> val;
  EXPECT_FALSE(r.getF64Field("percent", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_NEAR(*val, 0.75, 1e-6);
}

TEST_F(RedisRoundtrip, F32) {
  auto w = writer();
  ASSERT_FALSE(w.setF32Field("ratio", 1.5f).has_value());
  w.commit();

  auto r = reader();
  std::optional<float> val;
  EXPECT_FALSE(r.getF32Field("ratio", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_NEAR(*val, 1.5f, 1e-5f);
}

// =============================================================================
// Multiple fields in one hash
// =============================================================================

TEST_F(RedisRoundtrip, MultipleFields) {
  auto w = writer();
  w.setInt64Field("player_id", 99LL);
  w.setStringField("name", "Bob");
  w.setF64Field("percent", 0.42);
  w.setBoolField("active", true);
  w.commit();

  auto r = reader();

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

TEST_F(RedisRoundtrip, MissingKeyReturnsError) {
  // Do NOT write anything — key doesn't exist in Redis.
  auto r = reader();

  std::optional<int64_t> val;
  auto err = r.getInt64Field("v", val);
  EXPECT_TRUE(err.has_value()) << "Expected an error for missing key";
}

// =============================================================================
// getMimeType
// =============================================================================

TEST_F(RedisRoundtrip, MimeType) {
  auto w = writer();
  EXPECT_EQ(w.getMimeType(), "application/x-redis-hash");

  w.setStringField("x", "y");
  w.commit();

  auto r = reader();
  EXPECT_EQ(r.getMimeType(), "application/x-redis-hash");
}
