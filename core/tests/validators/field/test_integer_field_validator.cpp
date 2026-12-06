#include "nlohmann/json.hpp"

#include <cstdint>

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <boxpp/validators/field/integer_field_validator.hpp>
#include <gtest/gtest.h>

using json = nlohmann::json;

TEST(IntegerFieldValidatorTest, ValueInRangeValidates)
{
  const json data = {{"age", 30}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::IntegerFieldValidator<std::int32_t> validator("age", 0, 130);

  const auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(IntegerFieldValidatorTest, ValueOutOfRangeFails)
{
  const json data = {{"age", 200}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::IntegerFieldValidator<std::int32_t> validator("age", 0, 130);

  const auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(IntegerFieldValidatorTest, NullAllowedWhenNullable)
{
  const json data = {{"age", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::IntegerFieldValidator<std::int32_t> validator("age", 0, 130, false, true);

  const auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(IntegerFieldValidatorTest, NullRejectedWhenNotNullable)
{
  const json data = {{"age", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::IntegerFieldValidator<std::int32_t> validator("age", 0, 130);

  const auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}
