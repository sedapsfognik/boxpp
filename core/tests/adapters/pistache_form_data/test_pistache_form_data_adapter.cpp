#include "models/AddressValidator.hpp"

#include <boxpp/adapters/pistache/pistache_form_data_reader.hpp>
#include <gtest/gtest.h>

using namespace boxpp;

TEST(PistacheFormDataReaderTest, ParsesSimpleFormData) {
  std::map<std::string, std::string> formData = {{"user_id", "42"},
                                                 {"count", "100"}};

  PistacheFormDataReader reader(formData);

  std::optional<int32_t> userId, count;
  EXPECT_FALSE(reader.getInt32Field("user_id", userId));
  ASSERT_TRUE(userId.has_value());
  ASSERT_EQ(userId.value(), 42);
  EXPECT_FALSE(reader.getInt32Field("count", count));
  ASSERT_TRUE(count.has_value());
  ASSERT_EQ(count.value(), 100);
}

TEST(PistacheFormDataReaderTest, ParsesStringFields) {
  std::map<std::string, std::string> formData = {{"username", "john_doe"},
                                                 {"email", "john@example.com"}};

  PistacheFormDataReader reader(formData);

  std::optional<std::string> username, email;
  EXPECT_FALSE(reader.getStringField("username", username));
  ASSERT_TRUE(username.has_value());
  ASSERT_EQ(username.value(), "john_doe");
  EXPECT_FALSE(reader.getStringField("email", email));
  ASSERT_TRUE(email.has_value());
  ASSERT_EQ(email.value(), "john@example.com");
}

TEST(PistacheFormDataReaderTest, ParsesBooleanFields) {
  std::map<std::string, std::string> formData = {{"is_active", "true"},
                                                 {"is_verified", "false"},
                                                 {"flag1", "1"},
                                                 {"flag2", "0"}};

  PistacheFormDataReader reader(formData);

  std::optional<bool> isActive, isVerified, flag1, flag2;
  EXPECT_FALSE(reader.getBoolField("is_active", isActive));
  ASSERT_TRUE(isActive.has_value());
  ASSERT_TRUE(isActive.value());
  EXPECT_FALSE(reader.getBoolField("is_verified", isVerified));
  ASSERT_TRUE(isVerified.has_value());
  ASSERT_FALSE(isVerified.value());
  EXPECT_FALSE(reader.getBoolField("flag1", flag1));
  ASSERT_TRUE(flag1.has_value());
  ASSERT_TRUE(flag1.value());
  EXPECT_FALSE(reader.getBoolField("flag2", flag2));
  ASSERT_TRUE(flag2.has_value());
  ASSERT_FALSE(flag2.value());
}

TEST(PistacheFormDataReaderTest, ParsesIntegerFields) {
  std::map<std::string, std::string> formData = {{"age", "25"},
                                                 {"balance", "9876543210"}};

  PistacheFormDataReader reader(formData);

  std::optional<int32_t> age;
  std::optional<int64_t> balance;
  EXPECT_FALSE(reader.getInt32Field("age", age));
  ASSERT_TRUE(age.has_value());
  ASSERT_EQ(age.value(), 25);
  EXPECT_FALSE(reader.getInt64Field("balance", balance));
  ASSERT_TRUE(balance.has_value());
  ASSERT_EQ(balance.value(), 9876543210LL);
}

TEST(PistacheFormDataReaderTest, ParsesFloatingPointFields) {
  std::map<std::string, std::string> formData = {{"price", "29.99"},
                                                 {"discount", "0.15"}};

  PistacheFormDataReader reader(formData);

  std::optional<double> price, discount;
  EXPECT_FALSE(reader.getF64Field("price", price));
  ASSERT_TRUE(price.has_value());
  ASSERT_DOUBLE_EQ(price.value(), 29.99);
  EXPECT_FALSE(reader.getF64Field("discount", discount));
  ASSERT_TRUE(discount.has_value());
  ASSERT_DOUBLE_EQ(discount.value(), 0.15);
}

TEST(PistacheFormDataReaderTest, HandlesUnsignedIntegers) {
  std::map<std::string, std::string> formData = {{"quantity", "500"},
                                                 {"product_id", "12345"}};

  PistacheFormDataReader reader(formData);

  std::optional<uint32_t> quantity, productId;
  EXPECT_FALSE(reader.getUInt32Field("quantity", quantity));
  ASSERT_TRUE(quantity.has_value());
  ASSERT_EQ(quantity.value(), 500u);
  EXPECT_FALSE(reader.getUInt32Field("product_id", productId));
  ASSERT_TRUE(productId.has_value());
  ASSERT_EQ(productId.value(), 12345u);
}

TEST(PistacheFormDataReaderTest, ReturnsNulloptForMissingFields) {
  std::map<std::string, std::string> formData = {{"exists", "value"}};

  PistacheFormDataReader reader(formData);

  std::optional<int32_t> value;
  EXPECT_FALSE(reader.getInt32Field("missing", value));
  EXPECT_FALSE(value.has_value());
  EXPECT_TRUE(reader.hasField("missing"));
}

TEST(PistacheFormDataReaderTest, HandlesEmptyFormData) {
  std::map<std::string, std::string> formData;

  PistacheFormDataReader reader(formData);
  EXPECT_TRUE(reader.hasField("anything"));
}

TEST(PistacheFormDataReaderTest, IsStringFieldReturnsTrue) {
  std::map<std::string, std::string> formData = {{"name", "test"}};

  PistacheFormDataReader reader(formData);
  EXPECT_FALSE(reader.isStringField("name"));
}

TEST(PistacheFormDataReaderTest, IsBoolFieldDetectsBooleans) {
  std::map<std::string, std::string> formData = {{"flag", "true"},
                                                 {"not_flag", "hello"}};

  PistacheFormDataReader reader(formData);
  EXPECT_FALSE(reader.isBoolField("flag"));
  EXPECT_TRUE(reader.isBoolField("not_flag"));
}

TEST(PistacheFormDataReaderTest, HandlesInvalidInteger) {
  std::map<std::string, std::string> formData = {{"value", "not_a_number"}};

  PistacheFormDataReader reader(formData);

  std::optional<int32_t> value;
  EXPECT_TRUE(reader.getInt32Field("value", value)); // Type error returns error
}

TEST(PistacheFormDataReaderTest, HandlesInvalidDouble) {
  std::map<std::string, std::string> formData = {{"price", "invalid"}};

  PistacheFormDataReader reader(formData);

  std::optional<double> price;
  EXPECT_TRUE(reader.getF64Field("price", price)); // Type error returns error
}

TEST(PistacheFormDataReaderTest, ArrayMethodsReturnFalse) {
  std::map<std::string, std::string> formData = {{"value", "test"}};

  PistacheFormDataReader reader(formData);

  EXPECT_TRUE(reader.isArrayField("value"));
  size_t size;
  ASSERT_TRUE(reader.getArrayFieldSize("value", size));
  ASSERT_EQ(reader.getArrayFieldElement("value", 0), nullptr);
}

TEST(PistacheFormDataReaderTest, NestedObjectMethodsReturnFalse) {
  std::map<std::string, std::string> formData = {{"value", "test"}};

  PistacheFormDataReader reader(formData);

  EXPECT_TRUE(reader.isNestedObjectField("value"));
  ASSERT_EQ(reader.getNestedObjectField("value"), nullptr);
}

TEST(PistacheFormDataReaderTest, ConstructFromMap) {
  std::map<std::string, std::string> formData = {{"id", "123"},
                                                 {"name", "product"}};
  PistacheFormDataReader reader(formData);

  std::optional<int32_t> id;
  std::optional<std::string> name;
  EXPECT_FALSE(reader.getInt32Field("id", id));
  ASSERT_TRUE(id.has_value());
  ASSERT_EQ(id.value(), 123);
  EXPECT_FALSE(reader.getStringField("name", name));
  ASSERT_TRUE(name.has_value());
  ASSERT_EQ(name.value(), "product");
}

// Test with Address validator using form data
TEST(PistacheFormDataReaderTest, ValidatesAddressFromFormData) {
  std::map<std::string, std::string> formData = {
      {"street", "456 Oak Ave"}, {"city", "Portland"}, {"zipcode", "97201"}};

  PistacheFormDataReader reader(formData);

  auto [model, error] = AddressValidator::create(reader);
  EXPECT_TRUE(model != nullptr) << "Validation failed: " << error.value_or("");
  EXPECT_FALSE(error.has_value());
}

TEST(PistacheFormDataReaderTest, AddressValidationFailsWithMissingCity) {
  std::map<std::string, std::string> formData = {{"street", "456 Oak Ave"}};

  PistacheFormDataReader reader(formData);

  auto [model, error] = AddressValidator::create(reader);
  EXPECT_TRUE(model == nullptr) << "Should fail without 'city'";
  EXPECT_TRUE(error.has_value());
  EXPECT_NE(error.value().find("[city]"), std::string::npos);
}

TEST(PistacheFormDataReaderTest, AddressValidationFailsWithInvalidZipcode) {
  std::map<std::string, std::string> formData = {
      {"street", "456 Oak Ave"}, {"city", "Portland"}, {"zipcode", "abc"}};

  PistacheFormDataReader reader(formData);

  auto [model, error] = AddressValidator::create(reader);
  EXPECT_TRUE(model == nullptr) << "Should fail with invalid zipcode";
  EXPECT_TRUE(error.has_value());
  EXPECT_NE(error.value().find("[zipcode]"), std::string::npos);
}

TEST(PistacheFormDataReaderTest, AddressValidationFailsWithTooShortStreet) {
  std::map<std::string, std::string> formData = {{"street", "AB"},
                                                 {"city", "Portland"}};

  PistacheFormDataReader reader(formData);

  auto [model, error] = AddressValidator::create(reader);
  EXPECT_TRUE(model == nullptr) << "Should fail with street < 3 chars";
  EXPECT_TRUE(error.has_value());
  EXPECT_NE(error.value().find("[street]"), std::string::npos);
}
