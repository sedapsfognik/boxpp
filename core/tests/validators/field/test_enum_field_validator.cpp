#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gtest/gtest.h>
#include <boxpp/validators/field/string_enum_field_validator.hpp>

using json = nlohmann::json;

TEST(EnumFieldValidatorTest, AllowedValueValidates) {
  json data;
  data["status"] = "active";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::StringEnumFieldValidator validator(
      "status", {"active", "inactive", "suspended"});

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(EnumFieldValidatorTest, DisallowedValueFails) {
  json data;
  data["status"] = "unknown";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::StringEnumFieldValidator validator(
      "status", {"active", "inactive", "suspended"});

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}
