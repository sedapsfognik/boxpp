#include "generated/enums/UserRole.hpp"
#include "generated/enums/UserRoleConversions.hpp"
#include "generated/enums/UserStatus.hpp"
#include "generated/enums/UserStatusConversions.hpp"
#include "nlohmann/json.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/validators/field/IntegerEnumFieldValidator.hpp>
#include <boxpp/validators/field/StringEnumFieldValidator.hpp>
#include <gtest/gtest.h>

using json = nlohmann::json;

// Test IntegerEnumFieldValidator with UserStatus
TEST(EnumValidatorsIntegrationTest, IntegerEnumValidatesWithValidValue)
{
  const json data = {
    {"status", 2}, // UserStatus::Active
  };

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::IntegerEnumFieldValidator<boxpp::UserStatus> validator("status", false, false);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(EnumValidatorsIntegrationTest, IntegerEnumFailsWithInvalidValue)
{
  const json data = {
    {"status", 99}, // Invalid enum value
  };

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::IntegerEnumFieldValidator<boxpp::UserStatus> validator("status", false, false);

  const std::optional<std::string> error = validator.validate(reader);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error->find("invalid enum value"), std::string::npos);
}

TEST(EnumValidatorsIntegrationTest, IntegerEnumTestsAllValidValues)
{
  const std::vector<std::int32_t> validValues = {1, 2, 3, 4}; // Pending, Active, Suspended, Deactivated

  for (const std::int32_t val : validValues)
  {
    const json data = {{"status", val}};

    const boxpp::NlohmannJsonReader reader(data);
    const boxpp::IntegerEnumFieldValidator<boxpp::UserStatus> validator("status", false, false);

    const std::optional<std::string> error = validator.validate(reader);
    EXPECT_FALSE(error.has_value()) << "Failed for value: " << val;
  }
}

// Test StringEnumFieldValidator with UserRole
TEST(EnumValidatorsIntegrationTest, StringEnumValidatesWithValidValue)
{
  const json data = {{"role", "User"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::StringEnumFieldValidator validator("role", {"Admin", "Moderator", "User", "Guest"});

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(EnumValidatorsIntegrationTest, StringEnumFailsWithInvalidValue)
{
  const json data = {
    {"role", "SuperAdmin"}, // Not in allowed list
  };

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::StringEnumFieldValidator validator("role", {"Admin", "Moderator", "User", "Guest"});

  const std::optional<std::string> error = validator.validate(reader);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error->find("Allowed values"), std::string::npos);
}

TEST(EnumValidatorsIntegrationTest, StringEnumTestsAllValidValues)
{
  const std::vector<std::string> validRoles = {"Admin", "Moderator", "User", "Guest"};

  for (const auto& role : validRoles)
  {
    const json data = {{"role", role}};

    const boxpp::NlohmannJsonReader reader(data);
    const boxpp::StringEnumFieldValidator validator("role", {"Admin", "Moderator", "User", "Guest"});

    const std::optional<std::string> error = validator.validate(reader);
    EXPECT_FALSE(error.has_value()) << "Failed for role: " << role;
  }
}

// Test case sensitivity
TEST(EnumValidatorsIntegrationTest, StringEnumIsCaseSensitive)
{
  const json data = {
    {"role", "admin"}, // lowercase
  };

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::StringEnumFieldValidator validator("role", {"Admin", "Moderator", "User", "Guest"});

  const std::optional<std::string> error = validator.validate(reader);
  ASSERT_TRUE(error.has_value());
}

// Test enum conversions work correctly
TEST(EnumValidatorsIntegrationTest, EnumConversionsWorkCorrectly)
{
  // Test UserStatus conversions
  const auto status = boxpp::fromInt<boxpp::UserStatus>(2);
  ASSERT_TRUE(status.has_value());
  EXPECT_EQ(status.value(), boxpp::UserStatus::Active);

  const auto statusStr = boxpp::toString(boxpp::UserStatus::Active);
  ASSERT_TRUE(statusStr.has_value());
  EXPECT_EQ(statusStr.value(), "Active");

  const auto statusFromStr = boxpp::fromString<boxpp::UserStatus>("Active");
  ASSERT_TRUE(statusFromStr.has_value());
  EXPECT_EQ(statusFromStr.value(), boxpp::UserStatus::Active);

  // Test UserRole conversions
  const auto role = boxpp::fromInt<boxpp::UserRole>(2);
  ASSERT_TRUE(role.has_value());
  EXPECT_EQ(role.value(), boxpp::UserRole::User);

  const auto roleStr = boxpp::toString(boxpp::UserRole::User);
  ASSERT_TRUE(roleStr.has_value());
  EXPECT_EQ(roleStr.value(), "User");

  const auto roleFromStr = boxpp::fromString<boxpp::UserRole>("User");
  ASSERT_TRUE(roleFromStr.has_value());
  EXPECT_EQ(roleFromStr.value(), boxpp::UserRole::User);
}
