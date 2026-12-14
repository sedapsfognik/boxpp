#include <limits>
#include <optional>

#include <boxpp/validators/field/DoubleFieldValidator.hpp>
#include <gtest/gtest.h>

TEST(DoubleFieldValidatorTest, NumberInRangeValidates)
{
  const boxpp::DoubleFieldValidator<double> validator("price", 0.0, 10.0);

  EXPECT_FALSE(validator.validateValue(2.5).has_value());
}

TEST(DoubleFieldValidatorTest, NaNIsRefused)
{
  // A model is compared and ordered field by field; NaN equals nothing, so no field takes it.
  const boxpp::DoubleFieldValidator<double> unbounded("price", std::nullopt, std::nullopt);
  const boxpp::DoubleFieldValidator<float> narrow("ratio", std::nullopt, std::nullopt);

  const std::optional<std::string> error = unbounded.validateValue(std::numeric_limits<double>::quiet_NaN());
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error->find("price"), std::string::npos);
  EXPECT_TRUE(narrow.validateValue(std::numeric_limits<float>::quiet_NaN()).has_value());
}

TEST(DoubleFieldValidatorTest, InfinityIsANumber)
{
  const boxpp::DoubleFieldValidator<double> validator("price", std::nullopt, std::nullopt);

  EXPECT_FALSE(validator.validateValue(std::numeric_limits<double>::infinity()).has_value());
}
