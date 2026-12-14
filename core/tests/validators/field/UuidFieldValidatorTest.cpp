#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/validators/field/UuidFieldValidator.hpp>
#include <gtest/gtest.h>

using json = nlohmann::json;

// Valid RFC 4122 UUID tests
TEST(UuidFieldValidatorTest, ValidStandardFormat)
{
  const json data = {{"uuid", "550e8400-e29b-41d4-a716-446655440000"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid");

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(UuidFieldValidatorTest, ValidUppercase)
{
  const json data = {{"uuid", "550E8400-E29B-41D4-A716-446655440000"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid");

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(UuidFieldValidatorTest, ValidMixedCase)
{
  const json data = {{"uuid", "550e8400-E29b-41D4-A716-446655440000"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid");

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

// Invalid format tests
TEST(UuidFieldValidatorTest, InvalidMissingHyphens)
{
  const json data = {{"uuid", "550e8400e29b41d4a716446655440000"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid");

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
  EXPECT_NE(error->find("valid UUID"), std::string::npos);
}

TEST(UuidFieldValidatorTest, InvalidTooShort)
{
  const json data = {{"uuid", "550e8400-e29b-41d4-a716-4466554400"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid");

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(UuidFieldValidatorTest, InvalidChars)
{
  const json data = {{"uuid", "550e8400-e29b-41d4-a716-44665544000g"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid");

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(UuidFieldValidatorTest, InvalidWithBraces)
{
  const json data = {{"uuid", "{550e8400-e29b-41d4-a716-446655440000}"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid");

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(UuidFieldValidatorTest, InvalidURNFormat)
{
  const json data = {{"uuid", "urn:uuid:550e8400-e29b-41d4-a716-446655440000"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid");

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

// Required/Optional/Nullable tests
TEST(UuidFieldValidatorTest, MissingRequiredField)
{
  const json data = {{"other", "value"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid");

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
  EXPECT_NE(error->find("required"), std::string::npos);
}

TEST(UuidFieldValidatorTest, MissingOptionalField)
{
  const json data = {{"other", "value"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid", true);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(UuidFieldValidatorTest, EmptyStringNotNullable)
{
  const json data = {{"uuid", ""}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid");

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
  EXPECT_NE(error->find("empty"), std::string::npos);
}

TEST(UuidFieldValidatorTest, EmptyStringNullable)
{
  const json data = {{"uuid", ""}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid", false, true);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(UuidFieldValidatorTest, NullAllowedWhenNullable)
{
  const json data = {{"uuid", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid", false, true);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(UuidFieldValidatorTest, NullRejectedWhenNotNullable)
{
  const json data = {{"uuid", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::UuidFieldValidator validator("uuid");

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(UuidFieldValidatorTest, RealWorldUUIDs)
{
  // Test with some real-world UUID examples
  const std::vector<std::string> validUuids = {
    "00000000-0000-0000-0000-000000000000", // Nil UUID
    "123e4567-e89b-12d3-a456-426614174000",
    "c73bcdcc-2669-4bf6-81d3-e4ae73fb11fd",
    "C73BCDCC-2669-4BF6-81D3-E4AE73FB11FD",
    "a3bb189e-8bf9-3888-9912-ace4e6543002", // Version 3
    "f47ac10b-58cc-4372-a567-0e02b2c3d479", // Version 4
  };

  for (const auto& uuid : validUuids)
  {
    const json data = {{"uuid", uuid}};

    const boxpp::NlohmannJsonReader reader(data);
    const boxpp::UuidFieldValidator validator("uuid");

    const std::optional<std::string> error = validator.validate(reader);
    EXPECT_FALSE(error.has_value()) << "Failed for UUID: " << uuid;
  }
}
