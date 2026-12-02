#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gtest/gtest.h>
#include <boxpp/validators/field/string_validator.hpp>

using json = nlohmann::json;

TEST(StringFieldValidatorTest, LengthWithinBoundsValidates) {
  json data;
  data["username"] = "john_doe";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::StringFieldValidator validator("username", std::nullopt, 3, 20);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(StringFieldValidatorTest, TooShortFails) {
  json data;
  data["username"] = "ab";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::StringFieldValidator validator("username", std::nullopt, 3, 20);

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(StringFieldValidatorTest, NullAllowedWhenNullable) {
  json data;
  data["username"] = nullptr;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::StringFieldValidator validator("username", std::nullopt, 3, 20,
                                        std::nullopt, false, true);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(StringFieldValidatorTest, NullRejectedWhenNotNullable) {
  json data;
  data["username"] = nullptr;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::StringFieldValidator validator("username", std::nullopt, 3, 20);

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}
