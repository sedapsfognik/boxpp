// gtest-based tests for the Protobuf adapter and basic validators

#include "models/UserProfile.pb.h"
#include "models/UserProfileValidator.hpp"

#include <cstdint>
#include <optional>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/protobuf/ProtobufMessageReader.hpp>
#include <boxpp/validators/field/ArrayFieldValidator.hpp>
#include <boxpp/validators/field/BoolFieldValidator.hpp>
#include <boxpp/validators/field/IntegerFieldValidator.hpp>
#include <boxpp/validators/field/StringFieldValidator.hpp>
#include <gtest/gtest.h>

namespace
{

TEST(ProtobufAdapterTest, UsernameFieldValidates)
{
  boxpp::testproto::UserProfile profile;
  profile.set_username("alice");

  const boxpp::ProtobufMessageReader adapter(profile);
  const boxpp::StringFieldValidator usernameValidator("username", std::nullopt, 3, 20);

  const std::optional<std::string> error = usernameValidator.validate(adapter);
  EXPECT_FALSE(error.has_value());
}

TEST(ProtobufAdapterTest, MissingUsernameFails)
{
  const boxpp::testproto::UserProfile profile;

  const boxpp::ProtobufMessageReader adapter(profile);
  const boxpp::StringFieldValidator usernameValidator("username", std::nullopt, 3, 20);

  const std::optional<std::string> error = usernameValidator.validate(adapter);
  EXPECT_TRUE(error.has_value());
}

TEST(ProtobufAdapterTest, AgeInRangeValidates)
{
  boxpp::testproto::UserProfile profile;
  profile.set_age(30);

  const boxpp::ProtobufMessageReader adapter(profile);
  const boxpp::IntegerFieldValidator<int32_t> ageValidator("age", 0, 130);

  const std::optional<std::string> error = ageValidator.validate(adapter);
  EXPECT_FALSE(error.has_value());
}

TEST(ProtobufAdapterTest, AgeOutOfRangeFails)
{
  boxpp::testproto::UserProfile profile;
  profile.set_age(200);

  const boxpp::ProtobufMessageReader adapter(profile);
  const boxpp::IntegerFieldValidator<int32_t> ageValidator("age", 0, 130);

  const std::optional<std::string> error = ageValidator.validate(adapter);
  EXPECT_TRUE(error.has_value());
}

TEST(ProtobufAdapterTest, Int8FieldOverflowHandled)
{
  boxpp::testproto::UserProfile profile;
  profile.set_age(30);

  const boxpp::ProtobufMessageReader adapter(profile);
  std::optional<int8_t> v;
  EXPECT_FALSE(adapter.getInt8Field("age", v));
  ASSERT_TRUE(v.has_value());
  EXPECT_EQ(static_cast<std::int32_t>(v.value()), 30);

  profile.set_age(200);
  const boxpp::ProtobufMessageReader adapter2(profile);
  std::optional<int8_t> v2;
  EXPECT_TRUE(adapter2.getInt8Field("age", v2)); // Overflow returns error
}

TEST(ProtobufAdapterTest, LargeIntegersHandled)
{
  boxpp::testproto::UserProfile profile;
  profile.set_userid(5000000000LL);

  const boxpp::ProtobufMessageReader adapter(profile);

  std::optional<int64_t> bigId;
  EXPECT_FALSE(adapter.getInt64Field("userId", bigId));
  ASSERT_TRUE(bigId.has_value());
  EXPECT_EQ(bigId.value(), 5000000000LL);

  std::optional<int32_t> tooSmallForBigId;
  EXPECT_TRUE(adapter.getInt32Field("userId", tooSmallForBigId)); // Overflow returns error
}

TEST(ProtobufAdapterTest, BoolFieldValidates)
{
  boxpp::testproto::UserProfile profile;
  profile.set_isactive(true);

  const boxpp::ProtobufMessageReader adapter(profile);
  const boxpp::BoolFieldValidator activeValidator("isActive");

  const std::optional<std::string> error = activeValidator.validate(adapter);
  EXPECT_FALSE(error.has_value());
}

// A profile every required field of which is set.
boxpp::testproto::UserProfile validProfile()
{
  boxpp::testproto::UserProfile profile;
  profile.set_userid(7);
  profile.set_username("alice");
  profile.set_email("alice@example.com");
  profile.set_age(30);
  profile.set_score(10);
  profile.set_isactive(true);
  profile.mutable_address()->set_city("Springfield");
  return profile;
}

// A nested model is its own message (Address in UserProfile.proto), so the
// generated validator reads it, and an array of them, through the reader.
TEST(ProtobufAdapterTest, NestedModelsAreMessages)
{
  auto profile = validProfile();
  profile.set_statuscode(2);
  profile.set_role("Moderator");
  profile.add_previousaddresses()->set_city("Shelbyville");

  boxpp::ProtobufMessageReader reader(profile);
  const auto result = UserProfileValidator::create(reader);
  ASSERT_TRUE(result.ok()) << result.error.value_or("");
  EXPECT_EQ(result.model->address().city(), "Springfield");
  ASSERT_TRUE(result.model->previousAddresses().has_value());
  ASSERT_EQ(result.model->previousAddresses()->size(), 1u);
  const auto* const previous = boxpp::firstOf(*result.model->previousAddresses());
  ASSERT_NE(previous, nullptr);
  EXPECT_EQ(previous->city(), "Shelbyville");
  EXPECT_EQ(result.model->statusCode(), boxpp::UserStatus::Active);
  EXPECT_EQ(result.model->role(), boxpp::UserRole::Moderator);
}

// A string_enum field accepts its enum's values and nothing else.
TEST(ProtobufAdapterTest, StringEnumFieldTakesOnlyItsValues)
{
  auto profile = validProfile();
  profile.set_role("Overlord");
  boxpp::ProtobufMessageReader reader(profile);
  const auto result = UserProfileValidator::create(reader);
  ASSERT_FALSE(result.ok());
  EXPECT_NE(result.error->find("role"), std::string::npos) << *result.error;
}

// An integer_enum value the enum does not have is an error — also one that
// would wrap into a valid value when cast to the enum's uint8_t (258 → 2).
TEST(ProtobufAdapterTest, IntegerEnumFieldTakesOnlyItsValues)
{
  for (const std::int32_t value : {9, 258})
  {
    auto profile = validProfile();
    profile.set_statuscode(value);
    boxpp::ProtobufMessageReader reader(profile);
    const auto result = UserProfileValidator::create(reader);
    ASSERT_FALSE(result.ok()) << value;
    EXPECT_NE(result.error->find("statusCode"), std::string::npos) << *result.error;
  }
}

TEST(ProtobufAdapterTest, TagsFieldValidates)
{
  boxpp::testproto::UserProfile profile;
  profile.add_tags("one");
  profile.add_tags("two");

  const boxpp::ProtobufMessageReader adapter(profile);
  const boxpp::ArrayFieldValidator<boxpp::StringFieldValidator> tagsValidator("tags", std::nullopt, std::nullopt, true, false);

  const std::optional<std::string> error = tagsValidator.validate(adapter);
  EXPECT_FALSE(error.has_value());
}

} // namespace
