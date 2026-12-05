#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gtest/gtest.h>
#include <boxpp/validators/field/integer_field_validator.hpp>

using json = nlohmann::json;

TEST(IntegerFieldValidatorTest, ValueInRangeValidates) {
  json data;
  data["age"] = 30;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::IntegerFieldValidator<int32_t> validator("age", 0, 130);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(IntegerFieldValidatorTest, ValueOutOfRangeFails) {
  json data;
  data["age"] = 200;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::IntegerFieldValidator<int32_t> validator("age", 0, 130);

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(IntegerFieldValidatorTest, NullAllowedWhenNullable) {
  json data;
  data["age"] = nullptr;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::IntegerFieldValidator<int32_t> validator("age", 0, 130, false, true);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(IntegerFieldValidatorTest, NullRejectedWhenNotNullable) {
  json data;
  data["age"] = nullptr;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::IntegerFieldValidator<int32_t> validator("age", 0, 130);

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}
