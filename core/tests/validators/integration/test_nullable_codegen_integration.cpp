#include "models/NullableModelValidator.hpp"
#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gtest/gtest.h>

using json = nlohmann::json;

TEST(NullableCodegenIntegrationTest, RequiredNullableFieldAcceptsJsonNull)
{
  const json data = {{"requiredNullableString", nullptr}, {"requiredNonNullableString", "ok"}};

  const auto [model, error] = NullableModelValidator::create<boxpp::NlohmannJsonReader>(data.dump());
  EXPECT_TRUE(model != nullptr);
  EXPECT_FALSE(error.has_value()) << (error ? *error : "");
}

TEST(NullableCodegenIntegrationTest, RequiredNonNullableFieldRejectsJsonNull)
{
  const json data = {{"requiredNullableString", "ok"}, {"requiredNonNullableString", nullptr}};

  const auto [model, error] = NullableModelValidator::create<boxpp::NlohmannJsonReader>(data.dump());
  EXPECT_TRUE(model == nullptr);
  EXPECT_TRUE(error.has_value());
}

TEST(NullableCodegenIntegrationTest, OptionalNullableFieldsAcceptJsonNull)
{
  const json data = {
    {"requiredNullableString", "ok"},
    {"requiredNonNullableString", "ok"},

    {"optionalNullableInt", nullptr},
    {"optionalNullableBool", nullptr},
    {"optionalNullableArray", nullptr},
  };

  const auto [model, error] = NullableModelValidator::create<boxpp::NlohmannJsonReader>(data.dump());
  EXPECT_TRUE(model != nullptr);
  EXPECT_FALSE(error.has_value()) << (error ? *error : "");
}

TEST(NullableCodegenIntegrationTest, OptionalNullableFieldsMayBeMissing)
{
  const json data = {{"requiredNullableString", "ok"}, {"requiredNonNullableString", "ok"}};

  // omit optionalNullable* entirely

  const auto [model, error] = NullableModelValidator::create<boxpp::NlohmannJsonReader>(data.dump());
  EXPECT_TRUE(model != nullptr);
  EXPECT_FALSE(error.has_value()) << (error ? *error : "");
}
