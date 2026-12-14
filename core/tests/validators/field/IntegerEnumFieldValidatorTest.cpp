#include "generated/enums/UserStatus.hpp"
#include "generated/enums/UserStatusConversions.hpp"

#include <cstdint>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/validators/field/IntegerEnumFieldValidator.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace boxpp;

class IntegerEnumFieldValidatorTest : public ::testing::Test
{
protected:
  IntegerEnumFieldValidator<UserStatus> validator_{"user_status"};
};

TEST_F(IntegerEnumFieldValidatorTest, ValidEnumValue)
{
  const nlohmann::json jsonData = {{"user_status", 1}};
  const NlohmannJsonReader reader(jsonData);
  const std::optional<std::string> result = validator_.validate(reader);
  EXPECT_FALSE(result.has_value()); // No error means valid
}

TEST_F(IntegerEnumFieldValidatorTest, InvalidEnumValue)
{
  const nlohmann::json jsonData = {{"user_status", 99}};
  const NlohmannJsonReader reader(jsonData);
  const std::optional<std::string> result = validator_.validate(reader);
  EXPECT_TRUE(result.has_value()); // Has error means invalid
}

TEST_F(IntegerEnumFieldValidatorTest, InvalidValueIsNamedAsANumber)
{
  // UserStatus is a std::uint8_t enum: its value must not be written as a character.
  const nlohmann::json jsonData = {{"user_status", 0}};
  const NlohmannJsonReader reader(jsonData);
  EXPECT_EQ(validator_.validate(reader).value_or(""), "Field 'user_status' has invalid enum value: 0");
  EXPECT_EQ(validator_.validateValue(static_cast<UserStatus>(0)).value_or(""), "Field 'user_status' has invalid enum value: 0");
  EXPECT_EQ(validator_.validateValue(static_cast<UserStatus>(65)).value_or(""), "Field 'user_status' has invalid enum value: 65");
}

TEST_F(IntegerEnumFieldValidatorTest, NonIntegerField)
{
  const nlohmann::json jsonData = {{"user_status", "invalid"}};
  const NlohmannJsonReader reader(jsonData);
  const std::optional<std::string> result = validator_.validate(reader);
  EXPECT_TRUE(result.has_value()); // Has error means invalid
}

TEST_F(IntegerEnumFieldValidatorTest, AllValidEnumValues)
{
  // Test all valid values 1-4
  for (std::int32_t i = 1; i <= 4; ++i)
  {
    const nlohmann::json jsonData = {{"user_status", i}};
    const NlohmannJsonReader reader(jsonData);
    const std::optional<std::string> result = validator_.validate(reader);
    EXPECT_FALSE(result.has_value()) << "Failed for value: " << i;
  }
}
