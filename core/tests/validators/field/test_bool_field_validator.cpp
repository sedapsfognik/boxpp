#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <boxpp/validators/field/bool_field_validator.hpp>

using json = nlohmann::json;

TEST(BoolFieldValidatorTest, PresentTrueValidates) {
  json data;
  data["active"] = true;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::BoolFieldValidator validator("active");

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(BoolFieldValidatorTest, MissingRequiredFails) {
  json data = json::object();

  boxpp::NlohmannJsonReader reader(data);
  boxpp::BoolFieldValidator validator("active");

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(BoolFieldValidatorTest, NullAllowedWhenNullable) {
  json data;
  data["active"] = nullptr;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::BoolFieldValidator validator("active", false, true);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(BoolFieldValidatorTest, NullRejectedWhenNotNullable) {
  json data;
  data["active"] = nullptr;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::BoolFieldValidator validator("active");

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}
