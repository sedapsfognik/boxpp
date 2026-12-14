#include "nlohmann/json.hpp"

#include <cstdint>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/validators/field/IntegerFieldValidator.hpp>
#include <gtest/gtest.h>

using json = nlohmann::json;

TEST(IntegerFieldValidatorTest, ValueInRangeValidates)
{
  const json data = {{"age", 30}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::IntegerFieldValidator<std::int32_t> validator("age", 0, 130);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(IntegerFieldValidatorTest, ValueOutOfRangeFails)
{
  const json data = {{"age", 200}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::IntegerFieldValidator<std::int32_t> validator("age", 0, 130);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(IntegerFieldValidatorTest, ExcludedValueFails)
{
  const boxpp::IntegerFieldValidator<std::int64_t> validator("delta", -100, 100, false, false, {0, 7});

  const std::optional<std::string> zero = validator.validate(boxpp::NlohmannJsonReader(json{{"delta", 0}}));
  ASSERT_TRUE(zero.has_value());
  EXPECT_EQ(zero.value(), "Field 'delta' value 0 is not allowed");
  EXPECT_TRUE(validator.validateValue(7).has_value());
  EXPECT_FALSE(validator.validate(boxpp::NlohmannJsonReader(json{{"delta", -1}})).has_value());
  EXPECT_FALSE(validator.validateValue(1).has_value());
}

TEST(IntegerFieldValidatorTest, NullAllowedWhenNullable)
{
  const json data = {{"age", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::IntegerFieldValidator<std::int32_t> validator("age", 0, 130, false, true);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(IntegerFieldValidatorTest, NullRejectedWhenNotNullable)
{
  const json data = {{"age", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::IntegerFieldValidator<std::int32_t> validator("age", 0, 130);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}
