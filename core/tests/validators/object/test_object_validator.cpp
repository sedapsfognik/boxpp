#include "models/Address.hpp"
#include "models/AddressValidator.hpp"
#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

using json = nlohmann::json;

TEST(ObjectValidatorTest, ValidAddressPasses)
{
  const json data = {{"street", "123 Main St"}, {"city", "Springfield"}, {"zipcode", "12345"}};

  const auto [model, error] = AddressValidator::create<boxpp::NlohmannJsonReader>(data.dump());
  EXPECT_TRUE(model != nullptr);
  EXPECT_FALSE(error.has_value());
}

TEST(ObjectValidatorTest, MissingRequiredFieldFails)
{
  const json data = {{"street", "123 Main St"}};

  const auto [model, error] = AddressValidator::create<boxpp::NlohmannJsonReader>(data.dump());
  EXPECT_TRUE(model == nullptr);
  EXPECT_TRUE(error.has_value());
}

TEST(ObjectValidatorTest, MultipleErrorsAreCollected)
{
  const json data = {
    {"street", "A"},    // Too short (min 3 chars)
                        // Missing "city" (required)
    {"zipcode", "123"}, // Too short (min 5 chars)
  };

  const auto [model, error] = AddressValidator::create<boxpp::NlohmannJsonReader>(data.dump());
  EXPECT_TRUE(model == nullptr);
  ASSERT_TRUE(error.has_value());

  // All three errors should be present
  EXPECT_THAT(*error, ::testing::HasSubstr("street"));
  EXPECT_THAT(*error, ::testing::HasSubstr("city"));
  EXPECT_THAT(*error, ::testing::HasSubstr("zipcode"));
}
