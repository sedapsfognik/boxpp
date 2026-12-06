#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <boxpp/validators/field/string_enum_field_validator.hpp>
#include <gtest/gtest.h>

using json = nlohmann::json;

TEST(EnumFieldValidatorTest, AllowedValueValidates)
{
  const json data = {{"status", "active"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::StringEnumFieldValidator validator("status", {"active", "inactive", "suspended"});

  const auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(EnumFieldValidatorTest, DisallowedValueFails)
{
  const json data = {{"status", "unknown"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::StringEnumFieldValidator validator("status", {"active", "inactive", "suspended"});

  const auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}
