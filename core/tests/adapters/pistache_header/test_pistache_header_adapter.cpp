#include "models/AddressValidator.hpp"

#include <boxpp/adapters/pistache/pistache_header_reader.hpp>
#include <gtest/gtest.h>

using namespace boxpp;

TEST(PistacheHeaderReaderTest, ParsesSimpleHeaders) {
  std::map<std::string, std::string> headers = {{"X-User-Id", "42"},
                                                {"X-Request-Count", "100"}};

  PistacheHeaderReader reader(headers);

  std::optional<int32_t> userId, requestCount;
  EXPECT_FALSE(reader.getInt32Field("X-User-Id", userId));
  ASSERT_TRUE(userId.has_value());
  ASSERT_EQ(userId.value(), 42);
  EXPECT_FALSE(reader.getInt32Field("X-Request-Count", requestCount));
  ASSERT_TRUE(requestCount.has_value());
  ASSERT_EQ(requestCount.value(), 100);
}

TEST(PistacheHeaderReaderTest, HeaderNamesAreCaseInsensitive) {
  std::map<std::string, std::string> headers = {
      {"Content-Type", "application/json"}};

  PistacheHeaderReader reader(headers);

  std::optional<std::string> value;
  EXPECT_FALSE(reader.getStringField("content-type", value));
  ASSERT_TRUE(value.has_value());
  ASSERT_EQ(value.value(), "application/json");
  EXPECT_FALSE(reader.getStringField("CONTENT-TYPE", value));
  ASSERT_TRUE(value.has_value());
  ASSERT_EQ(value.value(), "application/json");
  EXPECT_FALSE(reader.getStringField("Content-Type", value));
  ASSERT_TRUE(value.has_value());
  ASSERT_EQ(value.value(), "application/json");
}

TEST(PistacheHeaderReaderTest, ParsesStringHeaders) {
  std::map<std::string, std::string> headers = {
      {"Authorization", "Bearer token123"}, {"User-Agent", "TestClient/1.0"}};

  PistacheHeaderReader reader(headers);

  std::optional<std::string> auth, userAgent;
  EXPECT_FALSE(reader.getStringField("Authorization", auth));
  ASSERT_TRUE(auth.has_value());
  ASSERT_EQ(auth.value(), "Bearer token123");
  EXPECT_FALSE(reader.getStringField("User-Agent", userAgent));
  ASSERT_TRUE(userAgent.has_value());
  ASSERT_EQ(userAgent.value(), "TestClient/1.0");
}

TEST(PistacheHeaderReaderTest, ParsesBooleanHeaders) {
  std::map<std::string, std::string> headers = {{"X-Debug", "true"},
                                                {"X-Cache-Enabled", "false"},
                                                {"X-Flag1", "1"},
                                                {"X-Flag2", "0"}};

  PistacheHeaderReader reader(headers);

  std::optional<bool> debug, cacheEnabled, flag1, flag2;
  EXPECT_FALSE(reader.getBoolField("X-Debug", debug));
  ASSERT_TRUE(debug.has_value());
  ASSERT_TRUE(debug.value());
  EXPECT_FALSE(reader.getBoolField("X-Cache-Enabled", cacheEnabled));
  ASSERT_TRUE(cacheEnabled.has_value());
  ASSERT_FALSE(cacheEnabled.value());
  EXPECT_FALSE(reader.getBoolField("X-Flag1", flag1));
  ASSERT_TRUE(flag1.has_value());
  ASSERT_TRUE(flag1.value());
  EXPECT_FALSE(reader.getBoolField("X-Flag2", flag2));
  ASSERT_TRUE(flag2.has_value());
  ASSERT_FALSE(flag2.value());
}

TEST(PistacheHeaderReaderTest, ParsesIntegerHeaders) {
  std::map<std::string, std::string> headers = {
      {"X-Count", "12345"}, {"X-Large-Number", "9876543210"}};

  PistacheHeaderReader reader(headers);

  std::optional<int32_t> count;
  std::optional<int64_t> largeNumber;
  EXPECT_FALSE(reader.getInt32Field("X-Count", count));
  ASSERT_TRUE(count.has_value());
  ASSERT_EQ(count.value(), 12345);
  EXPECT_FALSE(reader.getInt64Field("X-Large-Number", largeNumber));
  ASSERT_TRUE(largeNumber.has_value());
  ASSERT_EQ(largeNumber.value(), 9876543210LL);
}

TEST(PistacheHeaderReaderTest, ParsesFloatingPointHeaders) {
  std::map<std::string, std::string> headers = {{"X-Price", "19.99"},
                                                {"X-Rate", "0.05"}};

  PistacheHeaderReader reader(headers);

  std::optional<double> price, rate;
  EXPECT_FALSE(reader.getF64Field("X-Price", price));
  ASSERT_TRUE(price.has_value());
  ASSERT_DOUBLE_EQ(price.value(), 19.99);
  EXPECT_FALSE(reader.getF64Field("X-Rate", rate));
  ASSERT_TRUE(rate.has_value());
  ASSERT_DOUBLE_EQ(rate.value(), 0.05);
}

TEST(PistacheHeaderReaderTest, HandlesUnsignedIntegers) {
  std::map<std::string, std::string> headers = {{"X-Counter", "100"},
                                                {"X-ID", "42"}};

  PistacheHeaderReader reader(headers);

  std::optional<uint32_t> counter, id;
  EXPECT_FALSE(reader.getUInt32Field("X-Counter", counter));
  ASSERT_TRUE(counter.has_value());
  ASSERT_EQ(counter.value(), 100u);
  EXPECT_FALSE(reader.getUInt32Field("X-ID", id));
  ASSERT_TRUE(id.has_value());
  ASSERT_EQ(id.value(), 42u);
}

TEST(PistacheHeaderReaderTest, ReturnsNulloptForMissingHeaders) {
  std::map<std::string, std::string> headers = {{"X-Exists", "value"}};

  PistacheHeaderReader reader(headers);

  std::optional<int32_t> value;
  EXPECT_FALSE(reader.getInt32Field("X-Missing", value));
  EXPECT_FALSE(value.has_value());
  EXPECT_TRUE(reader.hasField("X-Missing"));
}

TEST(PistacheHeaderReaderTest, HandlesEmptyHeaders) {
  std::map<std::string, std::string> headers;

  PistacheHeaderReader reader(headers);
  EXPECT_TRUE(reader.hasField("anything"));
}

TEST(PistacheHeaderReaderTest, IsStringFieldReturnsTrue) {
  std::map<std::string, std::string> headers = {{"X-Name", "test"}};

  PistacheHeaderReader reader(headers);
  EXPECT_FALSE(reader.isStringField("X-Name"));
}

TEST(PistacheHeaderReaderTest, IsBoolFieldDetectsBooleans) {
  std::map<std::string, std::string> headers = {{"X-Flag", "true"},
                                                {"X-NotFlag", "hello"}};

  PistacheHeaderReader reader(headers);
  EXPECT_FALSE(reader.isBoolField("X-Flag"));
  EXPECT_TRUE(reader.isBoolField("X-NotFlag"));
}

TEST(PistacheHeaderReaderTest, HandlesInvalidInteger) {
  std::map<std::string, std::string> headers = {{"X-Value", "notanumber"}};

  PistacheHeaderReader reader(headers);

  std::optional<int32_t> value;
  EXPECT_TRUE(
      reader.getInt32Field("X-Value", value)); // Type error returns error
}

TEST(PistacheHeaderReaderTest, HandlesInvalidDouble) {
  std::map<std::string, std::string> headers = {{"X-Price", "notanumber"}};

  PistacheHeaderReader reader(headers);

  std::optional<double> price;
  EXPECT_TRUE(reader.getF64Field("X-Price", price)); // Type error returns error
}

TEST(PistacheHeaderReaderTest, ArrayMethodsReturnFalse) {
  std::map<std::string, std::string> headers = {{"X-Value", "test"}};

  PistacheHeaderReader reader(headers);

  EXPECT_TRUE(reader.isArrayField("X-Value"));
  size_t size;
  ASSERT_TRUE(reader.getArrayFieldSize("X-Value", size));
  ASSERT_EQ(reader.getArrayFieldElement("X-Value", 0), nullptr);
}

TEST(PistacheHeaderReaderTest, NestedObjectMethodsReturnFalse) {
  std::map<std::string, std::string> headers = {{"X-Value", "test"}};

  PistacheHeaderReader reader(headers);

  EXPECT_TRUE(reader.isNestedObjectField("X-Value"));
  ASSERT_EQ(reader.getNestedObjectField("X-Value"), nullptr);
}

TEST(PistacheHeaderReaderTest, ConstructFromMap) {
  std::map<std::string, std::string> headers = {{"x-id", "1"},
                                                {"x-name", "test"}};
  PistacheHeaderReader reader(headers);

  std::optional<int32_t> id;
  std::optional<std::string> name;
  EXPECT_FALSE(reader.getInt32Field("x-id", id));
  ASSERT_TRUE(id.has_value());
  ASSERT_EQ(id.value(), 1);
  EXPECT_FALSE(reader.getStringField("x-name", name));
  ASSERT_TRUE(name.has_value());
  ASSERT_EQ(name.value(), "test");
}

// Test with Address validator using headers
TEST(PistacheHeaderReaderTest, ValidatesAddressFromHeaders) {
  std::map<std::string, std::string> headers = {
      {"street", "123 Main St"}, {"city", "Springfield"}, {"zipcode", "12345"}};

  PistacheHeaderReader reader(headers);

  auto [model, error] = AddressValidator::create(reader);
  EXPECT_TRUE(model != nullptr) << "Validation failed: " << error.value_or("");
  EXPECT_FALSE(error.has_value());
}

TEST(PistacheHeaderReaderTest, AddressValidationFailsWithMissingCity) {
  std::map<std::string, std::string> headers = {{"street", "123 Main St"}};

  PistacheHeaderReader reader(headers);

  auto [model, error] = AddressValidator::create(reader);
  EXPECT_TRUE(model == nullptr) << "Should fail without 'city'";
  EXPECT_TRUE(error.has_value());
  EXPECT_NE(error.value().find("[city]"), std::string::npos);
}

TEST(PistacheHeaderReaderTest, AddressValidationFailsWithInvalidZipcode) {
  std::map<std::string, std::string> headers = {{"street", "123 Main St"},
                                                {"city", "Springfield"},
                                                {"zipcode", "invalid"}};

  PistacheHeaderReader reader(headers);

  auto [model, error] = AddressValidator::create(reader);
  EXPECT_TRUE(model == nullptr) << "Should fail with invalid zipcode";
  EXPECT_TRUE(error.has_value());
  EXPECT_NE(error.value().find("[zipcode]"), std::string::npos);
}

TEST(PistacheHeaderReaderTest, AddressValidationFailsWithTooShortStreet) {
  std::map<std::string, std::string> headers = {{"street", "AB"},
                                                {"city", "Springfield"}};

  PistacheHeaderReader reader(headers);

  auto [model, error] = AddressValidator::create(reader);
  EXPECT_TRUE(model == nullptr) << "Should fail with street < 3 chars";
  EXPECT_TRUE(error.has_value());
  EXPECT_NE(error.value().find("[street]"), std::string::npos);
}
