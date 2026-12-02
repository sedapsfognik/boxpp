#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include "generated/enums/UserStatus.hpp"
#include <boxpp/validators/field/integer_enum_field_validator.hpp>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace boxpp;

class IntegerEnumFieldValidatorTest : public ::testing::Test {
protected:
  IntegerEnumFieldValidator<UserStatus> validator{"user_status"};
};

TEST_F(IntegerEnumFieldValidatorTest, ValidEnumValue) {
  nlohmann::json jsonData = {{"user_status", 1}};
  NlohmannJsonReader reader(jsonData);
  auto result = validator.validate(reader);
  EXPECT_FALSE(result.has_value()); // No error means valid
}

TEST_F(IntegerEnumFieldValidatorTest, InvalidEnumValue) {
  nlohmann::json jsonData = {{"user_status", 99}};
  NlohmannJsonReader reader(jsonData);
  auto result = validator.validate(reader);
  EXPECT_TRUE(result.has_value()); // Has error means invalid
}

TEST_F(IntegerEnumFieldValidatorTest, NonIntegerField) {
  nlohmann::json jsonData = {{"user_status", "invalid"}};
  NlohmannJsonReader reader(jsonData);
  auto result = validator.validate(reader);
  EXPECT_TRUE(result.has_value()); // Has error means invalid
}

TEST_F(IntegerEnumFieldValidatorTest, AllValidEnumValues) {
  // Test all valid values 1-4
  for (int i = 1; i <= 4; ++i) {
    nlohmann::json jsonData = {{"user_status", i}};
    NlohmannJsonReader reader(jsonData);
    auto result = validator.validate(reader);
    EXPECT_FALSE(result.has_value()) << "Failed for value: " << i;
  }
}
