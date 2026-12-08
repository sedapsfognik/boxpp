#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <boxpp/validators/field/bool_field_validator.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

using json = nlohmann::json;

TEST(BoolFieldValidatorTest, PresentTrueValidates)
{
  const json data = {{"active", true}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::BoolFieldValidator validator("active");

  const auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(BoolFieldValidatorTest, MissingRequiredFails)
{
  const json data = json::object();

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::BoolFieldValidator validator("active");

  const auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(BoolFieldValidatorTest, NullAllowedWhenNullable)
{
  const json data = {{"active", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::BoolFieldValidator validator("active", false, true);

  const auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(BoolFieldValidatorTest, NullRejectedWhenNotNullable)
{
  const json data = {{"active", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::BoolFieldValidator validator("active");

  const auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}
