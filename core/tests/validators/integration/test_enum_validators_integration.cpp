#include "generated/enums/UserRole.hpp"
#include "generated/enums/UserStatus.hpp"
#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gtest/gtest.h>
#include <boxpp/validators/field/integer_enum_field_validator.hpp>
#include <boxpp/validators/field/string_enum_field_validator.hpp>

using json = nlohmann::json;

// Test IntegerEnumFieldValidator with UserStatus
TEST(EnumValidatorsIntegrationTest, IntegerEnumValidatesWithValidValue) {
  json data;
  data["status"] = 2; // UserStatus::Active

  boxpp::NlohmannJsonReader reader(data);
  boxpp::IntegerEnumFieldValidator<boxpp::UserStatus> validator("status", false,
                                                                false);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(EnumValidatorsIntegrationTest, IntegerEnumFailsWithInvalidValue) {
  json data;
  data["status"] = 99; // Invalid enum value

  boxpp::NlohmannJsonReader reader(data);
  boxpp::IntegerEnumFieldValidator<boxpp::UserStatus> validator("status", false,
                                                                false);

  auto error = validator.validate(reader);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error->find("invalid enum value"), std::string::npos);
}

TEST(EnumValidatorsIntegrationTest, IntegerEnumTestsAllValidValues) {
  std::vector<int> validValues = {1, 2, 3,
                                  4}; // Pending, Active, Suspended, Deactivated

  for (int val : validValues) {
    json data;
    data["status"] = val;

    boxpp::NlohmannJsonReader reader(data);
    boxpp::IntegerEnumFieldValidator<boxpp::UserStatus> validator("status",
                                                                  false, false);

    auto error = validator.validate(reader);
    EXPECT_FALSE(error.has_value()) << "Failed for value: " << val;
  }
}

// Test StringEnumFieldValidator with UserRole
TEST(EnumValidatorsIntegrationTest, StringEnumValidatesWithValidValue) {
  json data;
  data["role"] = "User";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::StringEnumFieldValidator validator(
      "role", {"Admin", "Moderator", "User", "Guest"});

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(EnumValidatorsIntegrationTest, StringEnumFailsWithInvalidValue) {
  json data;
  data["role"] = "SuperAdmin"; // Not in allowed list

  boxpp::NlohmannJsonReader reader(data);
  boxpp::StringEnumFieldValidator validator(
      "role", {"Admin", "Moderator", "User", "Guest"});

  auto error = validator.validate(reader);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error->find("Allowed values"), std::string::npos);
}

TEST(EnumValidatorsIntegrationTest, StringEnumTestsAllValidValues) {
  std::vector<std::string> validRoles = {"Admin", "Moderator", "User", "Guest"};

  for (const auto &role : validRoles) {
    json data;
    data["role"] = role;

    boxpp::NlohmannJsonReader reader(data);
    boxpp::StringEnumFieldValidator validator(
        "role", {"Admin", "Moderator", "User", "Guest"});

    auto error = validator.validate(reader);
    EXPECT_FALSE(error.has_value()) << "Failed for role: " << role;
  }
}

// Test case sensitivity
TEST(EnumValidatorsIntegrationTest, StringEnumIsCaseSensitive) {
  json data;
  data["role"] = "admin"; // lowercase

  boxpp::NlohmannJsonReader reader(data);
  boxpp::StringEnumFieldValidator validator(
      "role", {"Admin", "Moderator", "User", "Guest"});

  auto error = validator.validate(reader);
  ASSERT_TRUE(error.has_value());
}

// Test enum conversions work correctly
TEST(EnumValidatorsIntegrationTest, EnumConversionsWorkCorrectly) {
  // Test UserStatus conversions
  auto status = boxpp::fromInt<boxpp::UserStatus>(2);
  ASSERT_TRUE(status.has_value());
  EXPECT_EQ(status.value(), boxpp::UserStatus::Active);

  auto statusStr = boxpp::toString(boxpp::UserStatus::Active);
  ASSERT_TRUE(statusStr.has_value());
  EXPECT_EQ(statusStr.value(), "Active");

  auto statusFromStr = boxpp::fromString<boxpp::UserStatus>("Active");
  ASSERT_TRUE(statusFromStr.has_value());
  EXPECT_EQ(statusFromStr.value(), boxpp::UserStatus::Active);

  // Test UserRole conversions
  auto role = boxpp::fromInt<boxpp::UserRole>(2);
  ASSERT_TRUE(role.has_value());
  EXPECT_EQ(role.value(), boxpp::UserRole::User);

  auto roleStr = boxpp::toString(boxpp::UserRole::User);
  ASSERT_TRUE(roleStr.has_value());
  EXPECT_EQ(roleStr.value(), "User");

  auto roleFromStr = boxpp::fromString<boxpp::UserRole>("User");
  ASSERT_TRUE(roleFromStr.has_value());
  EXPECT_EQ(roleFromStr.value(), boxpp::UserRole::User);
}
