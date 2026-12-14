#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/validators/field/StringFieldValidator.hpp>
#include <gtest/gtest.h>

using json = nlohmann::json;

TEST(StringFieldValidatorTest, LengthWithinBoundsValidates)
{
  const json data = {{"username", "john_doe"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::StringFieldValidator validator("username", std::nullopt, 3, 20);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(StringFieldValidatorTest, TooShortFails)
{
  const json data = {{"username", "ab"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::StringFieldValidator validator("username", std::nullopt, 3, 20);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(StringFieldValidatorTest, NullAllowedWhenNullable)
{
  const json data = {{"username", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::StringFieldValidator validator("username", std::nullopt, 3, 20, std::nullopt, false, true);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(StringFieldValidatorTest, NullRejectedWhenNotNullable)
{
  const json data = {{"username", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::StringFieldValidator validator("username", std::nullopt, 3, 20);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

// Patterns are matched with Boost.Regex: libstdc++'s std::regex recursed per
// character and crashed the process on a ~100 KB value.
TEST(StringFieldValidatorTest, LongValuesAreMatchedWithoutCrashing)
{
  const boxpp::StringFieldValidator base64("attachment", std::string(R"((?:[A-Za-z0-9+/]{4})*(?:[A-Za-z0-9+/]{2}==|[A-Za-z0-9+/]{3}=)?)"));
  const std::string valid(4 * 1024 * 1024, 'A'); // 4 MB of base64 text
  EXPECT_FALSE(base64.validateValue(valid).has_value());

  const std::optional<std::string> err = base64.validateValue(valid + "!");
  ASSERT_TRUE(err.has_value());
  EXPECT_NE(err->find("does not match pattern"), std::string::npos);
  EXPECT_LT(err->size(), 512u) << "the error quotes a preview of the value, not all of it";
  EXPECT_NE(err->find("(4194305 characters)"), std::string::npos) << *err;
}

TEST(StringFieldValidatorTest, CombinedPatternsWithLookaheadStillWork)
{
  // what the type registry builds for a type that narrows its parent's pattern
  const boxpp::StringFieldValidator v("name", std::string(R"((?=(?:[A-Z].*)$)(?:.{2,}))"));
  EXPECT_FALSE(v.validateValue("Rex").has_value());
  EXPECT_TRUE(v.validateValue("rex").has_value());
  EXPECT_TRUE(v.validateValue("R").has_value());
}
