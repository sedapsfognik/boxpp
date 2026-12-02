#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include "models/NullableModelValidator.hpp"
#include "nlohmann/json.hpp"

#include <gtest/gtest.h>

using json = nlohmann::json;

TEST(NullableCodegenIntegrationTest, RequiredNullableFieldAcceptsJsonNull) {
  json data;
  data["requiredNullableString"] = nullptr;
  data["requiredNonNullableString"] = "ok";

  auto [model, error] =
      NullableModelValidator::create<boxpp::NlohmannJsonReader>(data.dump());
  EXPECT_TRUE(model != nullptr);
  EXPECT_FALSE(error.has_value()) << (error ? *error : "");
}

TEST(NullableCodegenIntegrationTest, RequiredNonNullableFieldRejectsJsonNull) {
  json data;
  data["requiredNullableString"] = "ok";
  data["requiredNonNullableString"] = nullptr;

  auto [model, error] =
      NullableModelValidator::create<boxpp::NlohmannJsonReader>(data.dump());
  EXPECT_TRUE(model == nullptr);
  EXPECT_TRUE(error.has_value());
}

TEST(NullableCodegenIntegrationTest, OptionalNullableFieldsAcceptJsonNull) {
  json data;
  data["requiredNullableString"] = "ok";
  data["requiredNonNullableString"] = "ok";

  data["optionalNullableInt"] = nullptr;
  data["optionalNullableBool"] = nullptr;
  data["optionalNullableArray"] = nullptr;

  auto [model, error] =
      NullableModelValidator::create<boxpp::NlohmannJsonReader>(data.dump());
  EXPECT_TRUE(model != nullptr);
  EXPECT_FALSE(error.has_value()) << (error ? *error : "");
}

TEST(NullableCodegenIntegrationTest, OptionalNullableFieldsMayBeMissing) {
  json data;
  data["requiredNullableString"] = "ok";
  data["requiredNonNullableString"] = "ok";

  // omit optionalNullable* entirely

  auto [model, error] =
      NullableModelValidator::create<boxpp::NlohmannJsonReader>(data.dump());
  EXPECT_TRUE(model != nullptr);
  EXPECT_FALSE(error.has_value()) << (error ? *error : "");
}
