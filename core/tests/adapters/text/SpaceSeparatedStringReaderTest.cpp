#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/adapters/text/SpaceSeparatedStringReader.hpp>
#include <gtest/gtest.h>

using namespace boxpp;

TEST(SpaceSeparatedStringReaderTest, ParsesIntAndDouble)
{
  const SpaceSeparatedStringReader reader("42 0.75", {"player_id", "percent"});

  std::optional<int64_t> playerId;
  std::optional<double> percent;
  EXPECT_FALSE(reader.getInt64Field("player_id", playerId));
  ASSERT_TRUE(playerId.has_value());
  EXPECT_EQ(playerId.value(), 42);
  EXPECT_FALSE(reader.getF64Field("percent", percent));
  ASSERT_TRUE(percent.has_value());
  EXPECT_DOUBLE_EQ(percent.value(), 0.75);
}

TEST(SpaceSeparatedStringReaderTest, CollapsesRunsOfWhitespace)
{
  const SpaceSeparatedStringReader reader("   7\t\t  0.1   ", {"id", "x"});

  std::optional<int64_t> id;
  std::optional<double> x;
  EXPECT_FALSE(reader.getInt64Field("id", id));
  ASSERT_TRUE(id.has_value());
  EXPECT_EQ(id.value(), 7);
  EXPECT_FALSE(reader.getF64Field("x", x));
  ASSERT_TRUE(x.has_value());
  EXPECT_DOUBLE_EQ(x.value(), 0.1);
}

TEST(SpaceSeparatedStringReaderTest, ReadsStringTokens)
{
  const SpaceSeparatedStringReader reader("hello world", {"a", "b"});

  std::optional<std::string> a, b;
  EXPECT_FALSE(reader.getStringField("a", a));
  EXPECT_FALSE(reader.getStringField("b", b));
  ASSERT_TRUE(a.has_value());
  ASSERT_TRUE(b.has_value());
  EXPECT_EQ(a.value(), "hello");
  EXPECT_EQ(b.value(), "world");
}

TEST(SpaceSeparatedStringReaderTest, TooFewTokensIsArityError)
{
  const SpaceSeparatedStringReader reader("42", {"player_id", "percent"});

  std::optional<int64_t> playerId;
  const std::optional<std::string> error = reader.getInt64Field("player_id", playerId);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error.value().find("Expected 2"), std::string::npos);
  EXPECT_NE(error.value().find("got 1"), std::string::npos);
}

TEST(SpaceSeparatedStringReaderTest, TooManyTokensIsArityError)
{
  const SpaceSeparatedStringReader reader("42 0.75 extra", {"player_id", "percent"});

  std::optional<double> percent;
  const std::optional<std::string> error = reader.getF64Field("percent", percent);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error.value().find("Expected 2"), std::string::npos);
  EXPECT_NE(error.value().find("got 3"), std::string::npos);
}

TEST(SpaceSeparatedStringReaderTest, EmptyStringWithFieldsIsArityError)
{
  const SpaceSeparatedStringReader reader("   ", {"player_id"});

  std::optional<int64_t> playerId;
  const std::optional<std::string> error = reader.getInt64Field("player_id", playerId);
  ASSERT_TRUE(error.has_value());
}

TEST(SpaceSeparatedStringReaderTest, EmptyStringWithNoFieldsIsOk)
{
  const SpaceSeparatedStringReader reader("", {});
  // No fields declared, no tokens -> no arity error; absent field reads as
  // nullopt.
  std::optional<int64_t> v;
  EXPECT_FALSE(reader.getInt64Field("missing", v));
  EXPECT_FALSE(v.has_value());
}

TEST(SpaceSeparatedStringReaderTest, NonNumericIntIsError)
{
  const SpaceSeparatedStringReader reader("abc 0.5", {"player_id", "percent"});

  std::optional<int64_t> playerId;
  const std::optional<std::string> error = reader.getInt64Field("player_id", playerId);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error.value().find("integer"), std::string::npos);
}

TEST(SpaceSeparatedStringReaderTest, NonNumericDoubleIsError)
{
  const SpaceSeparatedStringReader reader("42 abc", {"player_id", "percent"});

  std::optional<double> percent;
  const std::optional<std::string> error = reader.getF64Field("percent", percent);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error.value().find("float"), std::string::npos);
}

TEST(SpaceSeparatedStringReaderTest, FieldOrderIndependentOfReadOrder)
{
  // Tokens bound by position; reads may happen in any order.
  const SpaceSeparatedStringReader reader("100 0.25", {"player_id", "percent"});

  std::optional<double> percent;
  std::optional<int64_t> playerId;
  EXPECT_FALSE(reader.getF64Field("percent", percent));
  EXPECT_FALSE(reader.getInt64Field("player_id", playerId));
  ASSERT_TRUE(percent.has_value());
  ASSERT_TRUE(playerId.has_value());
  EXPECT_DOUBLE_EQ(percent.value(), 0.25);
  EXPECT_EQ(playerId.value(), 100);
}

TEST(SpaceSeparatedStringReaderTest, IntRangeOverflowIsError)
{
  // Out of int8 range.
  const SpaceSeparatedStringReader reader("9999", {"small"});

  std::optional<int8_t> small;
  const std::optional<std::string> error = reader.getInt8Field("small", small);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error.value().find("out of range"), std::string::npos);
}

// With lastTakesRest the last field takes the rest of the line (a Telegram
// command's free-text argument: "/refund 12 broken  box").
TEST(SpaceSeparatedStringReaderTest, LastTakesTheRestOfTheLine)
{
  const SpaceSeparatedStringReader reader("  12 broken  box \t", {"order_id", "reason"}, /*lastTakesRest=*/true);

  std::optional<uint64_t> orderId;
  std::optional<std::string> reason;
  EXPECT_FALSE(reader.getUInt64Field("order_id", orderId));
  EXPECT_FALSE(reader.getStringField("reason", reason));
  EXPECT_EQ(orderId, 12u);
  EXPECT_EQ(reason, "broken  box"); // inner spacing kept, the ends trimmed
}

TEST(SpaceSeparatedStringReaderTest, LastTakesRestStillNeedsEveryField)
{
  const SpaceSeparatedStringReader one("12", {"order_id", "reason"}, /*lastTakesRest=*/true);
  std::optional<uint64_t> orderId;
  EXPECT_TRUE(one.getUInt64Field("order_id", orderId).has_value()); // "Expected 2 value(s), got 1"

  const SpaceSeparatedStringReader exact("hello", {"text"}, /*lastTakesRest=*/true);
  std::optional<std::string> text;
  EXPECT_FALSE(exact.getStringField("text", text));
  EXPECT_EQ(text, "hello");
}

TEST(SpaceSeparatedStringReaderTest, WithoutLastTakesRestExtraTokensAreAnError)
{
  const SpaceSeparatedStringReader reader("12 broken box", {"order_id", "reason"});
  std::optional<uint64_t> orderId;
  EXPECT_TRUE(reader.getUInt64Field("order_id", orderId).has_value());
}
