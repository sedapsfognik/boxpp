// gtest-based tests for the Protobuf adapter and basic validators

#include "models/UserProfile.pb.h"

#include <boxpp/adapters/protobuf/protobuf_reader.hpp>
#include <gtest/gtest.h>
#include <boxpp/validators/field/array_field_validator.hpp>
#include <boxpp/validators/field/bool_field_validator.hpp>
#include <boxpp/validators/field/integer_field_validator.hpp>
#include <boxpp/validators/field/string_validator.hpp>

namespace {

TEST(ProtobufAdapterTest, UsernameFieldValidates) {
  boxpp::testproto::UserProfile profile;
  profile.set_username("alice");

  boxpp::ProtobufMessageReader adapter(profile);
  boxpp::StringFieldValidator usernameValidator("username", std::nullopt, 3,
                                                20);

  auto error = usernameValidator.validate(adapter);
  EXPECT_FALSE(error.has_value());
}

TEST(ProtobufAdapterTest, MissingUsernameFails) {
  boxpp::testproto::UserProfile profile;

  boxpp::ProtobufMessageReader adapter(profile);
  boxpp::StringFieldValidator usernameValidator("username", std::nullopt, 3,
                                                20);

  auto error = usernameValidator.validate(adapter);
  EXPECT_TRUE(error.has_value());
}

TEST(ProtobufAdapterTest, AgeInRangeValidates) {
  boxpp::testproto::UserProfile profile;
  profile.set_age(30);

  boxpp::ProtobufMessageReader adapter(profile);
  boxpp::IntegerFieldValidator<int32_t> ageValidator("age", 0, 130);

  auto error = ageValidator.validate(adapter);
  EXPECT_FALSE(error.has_value());
}

TEST(ProtobufAdapterTest, AgeOutOfRangeFails) {
  boxpp::testproto::UserProfile profile;
  profile.set_age(200);

  boxpp::ProtobufMessageReader adapter(profile);
  boxpp::IntegerFieldValidator<int32_t> ageValidator("age", 0, 130);

  auto error = ageValidator.validate(adapter);
  EXPECT_TRUE(error.has_value());
}

TEST(ProtobufAdapterTest, Int8FieldOverflowHandled) {
  boxpp::testproto::UserProfile profile;
  profile.set_age(30);

  boxpp::ProtobufMessageReader adapter(profile);
  std::optional<int8_t> v;
  EXPECT_FALSE(adapter.getInt8Field("age", v));
  ASSERT_TRUE(v.has_value());
  EXPECT_EQ(static_cast<int>(v.value()), 30);

  profile.set_age(200);
  boxpp::ProtobufMessageReader adapter2(profile);
  std::optional<int8_t> v2;
  EXPECT_TRUE(adapter2.getInt8Field("age", v2)); // Overflow returns error
}

TEST(ProtobufAdapterTest, LargeIntegersHandled) {
  boxpp::testproto::UserProfile profile;
  profile.set_userid(5000000000LL);

  boxpp::ProtobufMessageReader adapter(profile);

  std::optional<int64_t> bigId;
  EXPECT_FALSE(adapter.getInt64Field("userId", bigId));
  ASSERT_TRUE(bigId.has_value());
  EXPECT_EQ(bigId.value(), 5000000000LL);

  std::optional<int32_t> tooSmallForBigId;
  EXPECT_TRUE(adapter.getInt32Field(
      "userId", tooSmallForBigId)); // Overflow returns error
}

TEST(ProtobufAdapterTest, BoolFieldValidates) {
  boxpp::testproto::UserProfile profile;
  profile.set_isactive(true);

  boxpp::ProtobufMessageReader adapter(profile);
  boxpp::BoolFieldValidator activeValidator("isActive");

  auto error = activeValidator.validate(adapter);
  EXPECT_FALSE(error.has_value());
}

// Nested message tests disabled - address is now a separate model type
// TEST(ProtobufAdapterTest, NestedFieldValidates) { ... }

TEST(ProtobufAdapterTest, TagsFieldValidates) {
  boxpp::testproto::UserProfile profile;
  profile.add_tags("one");
  profile.add_tags("two");

  boxpp::ProtobufMessageReader adapter(profile);
  boxpp::ArrayFieldValidator<boxpp::StringFieldValidator> tagsValidator(
      "tags", std::nullopt, std::nullopt, true, false);

  auto error = tagsValidator.validate(adapter);
  EXPECT_FALSE(error.has_value());
}

} // namespace
