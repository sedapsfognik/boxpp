#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gtest/gtest.h>
#include <boxpp/validators/field/json_field_validator.hpp>

using json = nlohmann::json;

TEST(JsonFieldValidatorTest, ValidJsonStringPasses) {
  json data;
  data["payload"] = "{\"key\": 42}";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::JsonFieldValidator validator("payload");

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(JsonFieldValidatorTest, InvalidJsonStringFails) {
  json data;
  data["payload"] = "{invalid json";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::JsonFieldValidator validator("payload");

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(JsonFieldValidatorTest, NullAllowedWhenNullable) {
  json data;
  data["payload"] = nullptr;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::JsonFieldValidator validator("payload", false, true);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(JsonFieldValidatorTest, NullRejectedWhenNotNullable) {
  json data;
  data["payload"] = nullptr;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::JsonFieldValidator validator("payload");

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}
