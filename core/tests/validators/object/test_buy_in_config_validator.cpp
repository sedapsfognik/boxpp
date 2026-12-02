#include "models/BuyInConfigValidator.hpp"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

#include <gtest/gtest.h>

// =============================================================================
// BuyInConfigValidator::createFromMemory — validation tests
// Exercises all constrained field types:
//   • u32   (min=1)              : id, ancestor_id
//   • integer_enum               : money_type_id (MoneyType), currency_id
//   (Currency) • i32   (min=0)              : buy_in • optional<f64> (min=0) :
//   rake • optional<i8>  (min=0)      : re_entry • optional<i32> (min=0)      :
//   chips_amount • timestamp / optional<timestamp>: no constraints — cannot be
//   made to fail
// =============================================================================

TEST(BuyInConfigValidatorTest, AllFieldsFailValidation) {
  auto [model, error] = BuyInConfigValidator::create(
      /* id           */ uint32_t{0},
      /* ancestor_id  */ uint32_t{0},
      /* money_type_id*/ static_cast<boxpp::MoneyType>(99),
      /* currency_id  */ static_cast<boxpp::Currency>(99),
      /* buy_in       */ int32_t{-1},
      /* rake         */ std::optional<double>{-1.0},
      /* re_entry     */ std::optional<int8_t>{-1},
      /* chips_amount */ std::optional<int32_t>{-1},
      /* created_at   */ std::chrono::system_clock::time_point{},
      /* archived_at  */ std::nullopt);

  ASSERT_EQ(model, nullptr);
  ASSERT_TRUE(error.has_value());

  const std::string &err = *error;

  EXPECT_NE(err.find("id"), std::string::npos)
      << "Expected 'id' error in: " << err;
  EXPECT_NE(err.find("ancestor_id"), std::string::npos)
      << "Expected 'ancestor_id' error in: " << err;
  EXPECT_NE(err.find("money_type_id"), std::string::npos)
      << "Expected 'money_type_id' error in: " << err;
  EXPECT_NE(err.find("currency_id"), std::string::npos)
      << "Expected 'currency_id' error in: " << err;
  EXPECT_NE(err.find("buy_in"), std::string::npos)
      << "Expected 'buy_in' error in: " << err;
  EXPECT_NE(err.find("rake"), std::string::npos)
      << "Expected 'rake' error in: " << err;
  EXPECT_NE(err.find("re_entry"), std::string::npos)
      << "Expected 're_entry' error in: " << err;
  EXPECT_NE(err.find("chips_amount"), std::string::npos)
      << "Expected 'chips_amount' error in: " << err;

  std::cout << "\n--- Validation error report ---\n";
  std::size_t pos = 0;
  std::size_t start = 0;
  while ((pos = err.find("; ", start)) != std::string::npos) {
    std::cout << "  \u2022 " << err.substr(start, pos - start) << '\n';
    start = pos + 2;
  }
  std::cout << "  \u2022 " << err.substr(start) << '\n';
  std::cout << "-------------------------------\n";
}

TEST(BuyInConfigValidatorTest, ValidFieldsSucceed) {
  auto [model, error] = BuyInConfigValidator::create(
      /* id           */ uint32_t{1},
      /* ancestor_id  */ uint32_t{1},
      /* money_type_id*/ boxpp::MoneyType::RealMoney,
      /* currency_id  */ boxpp::Currency::USD,
      /* buy_in       */ int32_t{1000},
      /* rake         */ std::optional<double>{5.5},
      /* re_entry     */ std::optional<int8_t>{1},
      /* chips_amount */ std::optional<int32_t>{5000},
      /* created_at   */ std::chrono::system_clock::now(),
      /* archived_at  */ std::nullopt);

  ASSERT_NE(model, nullptr);
  ASSERT_FALSE(error.has_value());

  EXPECT_EQ(model->id(), 1u);
  EXPECT_EQ(model->ancestor_id(), 1u);
  EXPECT_EQ(model->money_type_id(), boxpp::MoneyType::RealMoney);
  EXPECT_EQ(model->currency_id(), boxpp::Currency::USD);
  EXPECT_EQ(model->buy_in(), 1000);
  ASSERT_TRUE(model->rake().has_value());
  EXPECT_DOUBLE_EQ(*model->rake(), 5.5);
  ASSERT_TRUE(model->re_entry().has_value());
  EXPECT_EQ(*model->re_entry(), 1);
  ASSERT_TRUE(model->chips_amount().has_value());
  EXPECT_EQ(*model->chips_amount(), 5000);
}
