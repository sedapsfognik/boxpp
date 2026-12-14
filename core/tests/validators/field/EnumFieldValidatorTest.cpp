#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/validators/field/StringEnumFieldValidator.hpp>
#include <gtest/gtest.h>

using json = nlohmann::json;

TEST(EnumFieldValidatorTest, AllowedValueValidates)
{
  const json data = {{"status", "active"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::StringEnumFieldValidator validator("status", {"active", "inactive", "suspended"});

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(EnumFieldValidatorTest, DisallowedValueFails)
{
  const json data = {{"status", "unknown"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::StringEnumFieldValidator validator("status", {"active", "inactive", "suspended"});

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}
