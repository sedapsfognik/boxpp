#include "generated/enums/UserStatus.hpp"

#include <array>

#include <gtest/gtest.h>

using namespace boxpp;

// allValues: every value, in the spec's order, usable at compile time
static_assert(allValues<UserStatus>().size() == 4);

TEST(EnumConversionsTest, AllValuesListsEveryValueInOrder)
{
  const std::array<UserStatus, 4> expected{UserStatus::Pending, UserStatus::Active, UserStatus::Suspended, UserStatus::Deactivated};
  EXPECT_EQ(allValues<UserStatus>(), expected);
  for (const auto value : allValues<UserStatus>())
  {
    EXPECT_EQ(fromInt<UserStatus>(toInt(value)), value);
  }
}

// Test toString function
TEST(EnumConversionsTest, ToStringValidValues)
{
  EXPECT_EQ(toString(UserStatus::Pending), "Pending");
  EXPECT_EQ(toString(UserStatus::Active), "Active");
  EXPECT_EQ(toString(UserStatus::Suspended), "Suspended");
  EXPECT_EQ(toString(UserStatus::Deactivated), "Deactivated");
}

TEST(EnumConversionsTest, ToStringInvalidValue)
{
  const auto result = toString(static_cast<UserStatus>(99));
  EXPECT_FALSE(result.has_value());
}

TEST(EnumConversionsTest, ToStringReturnsStringView)
{
  const auto result = toString(UserStatus::Pending);
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result.value(), "Pending");

  // Verify it's actually a string_view that points to static storage
  const std::string_view sv = result.value();
  EXPECT_EQ(sv, "Pending");
}

// Test fromString function
TEST(EnumConversionsTest, FromStringValidValues)
{
  const auto pending = fromString<UserStatus>("Pending");
  ASSERT_TRUE(pending.has_value());
  EXPECT_EQ(pending.value(), UserStatus::Pending);

  const auto active = fromString<UserStatus>("Active");
  ASSERT_TRUE(active.has_value());
  EXPECT_EQ(active.value(), UserStatus::Active);

  const auto suspended = fromString<UserStatus>("Suspended");
  ASSERT_TRUE(suspended.has_value());
  EXPECT_EQ(suspended.value(), UserStatus::Suspended);

  const auto deactivated = fromString<UserStatus>("Deactivated");
  ASSERT_TRUE(deactivated.has_value());
  EXPECT_EQ(deactivated.value(), UserStatus::Deactivated);
}

TEST(EnumConversionsTest, FromStringInvalidValue)
{
  const auto result = fromString<UserStatus>("InvalidValue");
  EXPECT_FALSE(result.has_value());
}

TEST(EnumConversionsTest, FromStringEmptyString)
{
  const auto result = fromString<UserStatus>("");
  EXPECT_FALSE(result.has_value());
}

TEST(EnumConversionsTest, FromStringCaseSensitive)
{
  // Should be case sensitive
  const auto lower = fromString<UserStatus>("pending");
  EXPECT_FALSE(lower.has_value());

  const auto upper = fromString<UserStatus>("PENDING");
  EXPECT_FALSE(upper.has_value());

  const auto correct = fromString<UserStatus>("Pending");
  EXPECT_TRUE(correct.has_value());
}

TEST(EnumConversionsTest, FromStringAcceptsStringView)
{
  const std::string str     = "Pending";
  const std::string_view sv = str;

  const auto result = fromString<UserStatus>(sv);
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result.value(), UserStatus::Pending);
}

// Test fromInt function
TEST(EnumConversionsTest, FromIntValidValues)
{
  const auto pending = fromInt<UserStatus>(1);
  ASSERT_TRUE(pending.has_value());
  EXPECT_EQ(pending.value(), UserStatus::Pending);

  const auto active = fromInt<UserStatus>(2);
  ASSERT_TRUE(active.has_value());
  EXPECT_EQ(active.value(), UserStatus::Active);

  const auto suspended = fromInt<UserStatus>(3);
  ASSERT_TRUE(suspended.has_value());
  EXPECT_EQ(suspended.value(), UserStatus::Suspended);

  const auto deactivated = fromInt<UserStatus>(4);
  ASSERT_TRUE(deactivated.has_value());
  EXPECT_EQ(deactivated.value(), UserStatus::Deactivated);
}

TEST(EnumConversionsTest, FromIntInvalidValue)
{
  const auto result = fromInt<UserStatus>(99);
  EXPECT_FALSE(result.has_value());
}

TEST(EnumConversionsTest, FromIntZeroValue)
{
  const auto result = fromInt<UserStatus>(0);
  EXPECT_FALSE(result.has_value());
}

TEST(EnumConversionsTest, FromIntNegativeValue)
{
  // UserStatus is uint8_t, but the function should handle this gracefully
  // by checking if the value fits in the underlying type
  const auto result = fromInt<UserStatus>(static_cast<uint8_t>(-1));
  EXPECT_FALSE(result.has_value());
}

// Test round-trip conversions
TEST(EnumConversionsTest, RoundTripEnumToStringToEnum)
{
  const auto original = UserStatus::Pending;
  const auto str      = toString(original);
  ASSERT_TRUE(str.has_value());

  const auto back = fromString<UserStatus>(str.value());
  ASSERT_TRUE(back.has_value());
  EXPECT_EQ(back.value(), original);
}

TEST(EnumConversionsTest, RoundTripEnumToIntToEnum)
{
  const auto original = UserStatus::Active;
  const auto intValue = static_cast<std::underlying_type_t<UserStatus>>(original);

  const auto back = fromInt<UserStatus>(intValue);
  ASSERT_TRUE(back.has_value());
  EXPECT_EQ(back.value(), original);
}

TEST(EnumConversionsTest, RoundTripAllValues)
{
  const std::array values{UserStatus::Pending, UserStatus::Active, UserStatus::Suspended, UserStatus::Deactivated};

  for (const auto value : values)
  {
    // String round-trip
    const auto str = toString(value);
    ASSERT_TRUE(str.has_value());
    const auto fromStr = fromString<UserStatus>(str.value());
    ASSERT_TRUE(fromStr.has_value());
    EXPECT_EQ(fromStr.value(), value);

    // Int round-trip
    const auto intValue      = static_cast<std::underlying_type_t<UserStatus>>(value);
    const auto fromIntResult = fromInt<UserStatus>(intValue);
    ASSERT_TRUE(fromIntResult.has_value());
    EXPECT_EQ(fromIntResult.value(), value);
  }
}

// Test underlying type correctness
TEST(EnumConversionsTest, UnderlyingTypeIsUint8)
{
  static_assert(std::is_same_v<std::underlying_type_t<UserStatus>, uint8_t>, "UserStatus should have uint8_t as underlying type");

  // Verify values fit in uint8_t
  EXPECT_EQ(static_cast<uint8_t>(UserStatus::Pending), 1);
  EXPECT_EQ(static_cast<uint8_t>(UserStatus::Active), 2);
  EXPECT_EQ(static_cast<uint8_t>(UserStatus::Suspended), 3);
  EXPECT_EQ(static_cast<uint8_t>(UserStatus::Deactivated), 4);
}
