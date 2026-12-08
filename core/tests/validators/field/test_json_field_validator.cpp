#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <boxpp/validators/field/json_field_validator.hpp>
#include <gtest/gtest.h>

using json = nlohmann::json;

TEST(JsonFieldValidatorTest, ValidJsonStringPasses)
{
  const json data = {{"payload", "{\"key\": 42}"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::JsonFieldValidator validator("payload");

  const auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(JsonFieldValidatorTest, InvalidJsonStringFails)
{
  const json data = {{"payload", "{invalid json"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::JsonFieldValidator validator("payload");

  const auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(JsonFieldValidatorTest, NullAllowedWhenNullable)
{
  const json data = {{"payload", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::JsonFieldValidator validator("payload", false, true);

  const auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(JsonFieldValidatorTest, NullRejectedWhenNotNullable)
{
  const json data = {{"payload", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::JsonFieldValidator validator("payload");

  const auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}
