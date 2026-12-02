#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gtest/gtest.h>
#include <boxpp/validators/field/uuid_field_validator.hpp>

using json = nlohmann::json;

// Valid RFC 4122 UUID tests
TEST(UuidFieldValidatorTest, ValidStandardFormat) {
  json data;
  data["uuid"] = "550e8400-e29b-41d4-a716-446655440000";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid");

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(UuidFieldValidatorTest, ValidUppercase) {
  json data;
  data["uuid"] = "550E8400-E29B-41D4-A716-446655440000";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid");

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(UuidFieldValidatorTest, ValidMixedCase) {
  json data;
  data["uuid"] = "550e8400-E29b-41D4-A716-446655440000";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid");

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

// Invalid format tests
TEST(UuidFieldValidatorTest, InvalidMissingHyphens) {
  json data;
  data["uuid"] = "550e8400e29b41d4a716446655440000";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid");

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
  EXPECT_NE(error->find("valid UUID"), std::string::npos);
}

TEST(UuidFieldValidatorTest, InvalidTooShort) {
  json data;
  data["uuid"] = "550e8400-e29b-41d4-a716-4466554400";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid");

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(UuidFieldValidatorTest, InvalidChars) {
  json data;
  data["uuid"] = "550e8400-e29b-41d4-a716-44665544000g";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid");

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(UuidFieldValidatorTest, InvalidWithBraces) {
  json data;
  data["uuid"] = "{550e8400-e29b-41d4-a716-446655440000}";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid");

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(UuidFieldValidatorTest, InvalidURNFormat) {
  json data;
  data["uuid"] = "urn:uuid:550e8400-e29b-41d4-a716-446655440000";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid");

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

// Required/Optional/Nullable tests
TEST(UuidFieldValidatorTest, MissingRequiredField) {
  json data;
  data["other"] = "value";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid");

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
  EXPECT_NE(error->find("required"), std::string::npos);
}

TEST(UuidFieldValidatorTest, MissingOptionalField) {
  json data;
  data["other"] = "value";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid", true);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(UuidFieldValidatorTest, EmptyStringNotNullable) {
  json data;
  data["uuid"] = "";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid");

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
  EXPECT_NE(error->find("empty"), std::string::npos);
}

TEST(UuidFieldValidatorTest, EmptyStringNullable) {
  json data;
  data["uuid"] = "";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid", false, true);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(UuidFieldValidatorTest, NullAllowedWhenNullable) {
  json data;
  data["uuid"] = nullptr;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid", false, true);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(UuidFieldValidatorTest, NullRejectedWhenNotNullable) {
  json data;
  data["uuid"] = nullptr;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::UuidFieldValidator validator("uuid");

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(UuidFieldValidatorTest, RealWorldUUIDs) {
  // Test with some real-world UUID examples
  std::vector<std::string> validUuids = {
      "00000000-0000-0000-0000-000000000000", // Nil UUID
      "123e4567-e89b-12d3-a456-426614174000",
      "c73bcdcc-2669-4bf6-81d3-e4ae73fb11fd",
      "C73BCDCC-2669-4BF6-81D3-E4AE73FB11FD",
      "a3bb189e-8bf9-3888-9912-ace4e6543002", // Version 3
      "f47ac10b-58cc-4372-a567-0e02b2c3d479", // Version 4
  };

  for (const auto &uuid : validUuids) {
    json data;
    data["uuid"] = uuid;

    boxpp::NlohmannJsonReader reader(data);
    boxpp::UuidFieldValidator validator("uuid");

    auto error = validator.validate(reader);
    EXPECT_FALSE(error.has_value()) << "Failed for UUID: " << uuid;
  }
}
