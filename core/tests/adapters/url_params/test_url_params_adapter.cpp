#include "models/Address.pb.h"
#include "models/AddressValidator.hpp"
#include "models/UserProfile.pb.h"
#include "nlohmann/json.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <boxpp/adapters/pistache/url_params_reader.hpp>
#include <boxpp/adapters/protobuf/protobuf_reader.hpp>
#include <gtest/gtest.h>

using namespace boxpp;

TEST(UrlParamsReaderTest, ParsesSimpleQueryString)
{
  const UrlParamsReader reader("x=1&y=2");

  std::optional<int32_t> x, y;
  EXPECT_FALSE(reader.getInt32Field("x", x));
  ASSERT_TRUE(x.has_value());
  ASSERT_EQ(x.value(), 1);
  EXPECT_FALSE(reader.getInt32Field("y", y));
  ASSERT_TRUE(y.has_value());
  ASSERT_EQ(y.value(), 2);
}

TEST(UrlParamsReaderTest, ParsesQueryStringWithQuestionMark)
{
  const UrlParamsReader reader("?name=test&age=25");

  std::optional<std::string> name;
  std::optional<int32_t> age;
  EXPECT_FALSE(reader.getStringField("name", name));
  ASSERT_TRUE(name.has_value());
  ASSERT_EQ(name.value(), "test");
  EXPECT_FALSE(reader.getInt32Field("age", age));
  ASSERT_TRUE(age.has_value());
  ASSERT_EQ(age.value(), 25);
}

TEST(UrlParamsReaderTest, HandlesUrlEncoding)
{
  const UrlParamsReader reader("name=John+Doe&message=Hello%20World");

  std::optional<std::string> name, message;
  EXPECT_FALSE(reader.getStringField("name", name));
  ASSERT_TRUE(name.has_value());
  ASSERT_EQ(name.value(), "John Doe");
  EXPECT_FALSE(reader.getStringField("message", message));
  ASSERT_TRUE(message.has_value());
  ASSERT_EQ(message.value(), "Hello World");
}

TEST(UrlParamsReaderTest, ParsesBooleanValues)
{
  const UrlParamsReader reader("flag1=true&flag2=false&flag3=1&flag4=0");

  std::optional<bool> flag1, flag2, flag3, flag4;
  EXPECT_FALSE(reader.getBoolField("flag1", flag1));
  ASSERT_TRUE(flag1.has_value());
  ASSERT_TRUE(flag1.value());
  EXPECT_FALSE(reader.getBoolField("flag2", flag2));
  ASSERT_TRUE(flag2.has_value());
  ASSERT_FALSE(flag2.value());
  EXPECT_FALSE(reader.getBoolField("flag3", flag3));
  ASSERT_TRUE(flag3.has_value());
  ASSERT_TRUE(flag3.value());
  EXPECT_FALSE(reader.getBoolField("flag4", flag4));
  ASSERT_TRUE(flag4.has_value());
  ASSERT_FALSE(flag4.value());
}

TEST(UrlParamsReaderTest, ParsesFloatingPointValues)
{
  const UrlParamsReader reader("price=19.99&rate=0.05");

  std::optional<double> price, rate;
  EXPECT_FALSE(reader.getF64Field("price", price));
  ASSERT_TRUE(price.has_value());
  ASSERT_DOUBLE_EQ(price.value(), 19.99);
  EXPECT_FALSE(reader.getF64Field("rate", rate));
  ASSERT_TRUE(rate.has_value());
  ASSERT_DOUBLE_EQ(rate.value(), 0.05);
}

TEST(UrlParamsReaderTest, HandlesUnsignedIntegers)
{
  const UrlParamsReader reader("count=100&id=42");

  std::optional<uint32_t> count, id;
  EXPECT_FALSE(reader.getUInt32Field("count", count));
  ASSERT_TRUE(count.has_value());
  ASSERT_EQ(count.value(), 100u);
  EXPECT_FALSE(reader.getUInt32Field("id", id));
  ASSERT_TRUE(id.has_value());
  ASSERT_EQ(id.value(), 42u);
}

TEST(UrlParamsReaderTest, ReturnsNulloptForMissingFields)
{
  const UrlParamsReader reader("x=1");

  std::optional<int32_t> y;
  EXPECT_FALSE(reader.getInt32Field("y", y));
  EXPECT_FALSE(y.has_value());
  EXPECT_TRUE(reader.hasField("y"));
}

TEST(UrlParamsReaderTest, HandlesEmptyQueryString)
{
  const UrlParamsReader reader("");
  EXPECT_TRUE(reader.hasField("anything"));
}

TEST(UrlParamsReaderTest, IsStringFieldReturnsTrue)
{
  const UrlParamsReader reader("name=test");
  EXPECT_FALSE(reader.isStringField("name"));
}

TEST(UrlParamsReaderTest, IsBoolFieldDetectsBooleans)
{
  const UrlParamsReader reader("flag=true&notflag=hello");
  EXPECT_FALSE(reader.isBoolField("flag"));
  EXPECT_TRUE(reader.isBoolField("notflag"));
}

TEST(UrlParamsReaderTest, HandlesInvalidInteger)
{
  const UrlParamsReader reader("x=notanumber");

  std::optional<int32_t> x;
  EXPECT_TRUE(reader.getInt32Field("x", x)); // Type error returns error
}

TEST(UrlParamsReaderTest, HandlesInvalidDouble)
{
  const UrlParamsReader reader("price=notanumber");

  std::optional<double> price;
  EXPECT_TRUE(reader.getF64Field("price", price)); // Type error returns error
}

TEST(UrlParamsReaderTest, ArrayMethodsReturnFalse)
{
  const UrlParamsReader reader("x=1");

  EXPECT_TRUE(reader.isArrayField("x"));
  std::uint64_t size = 0;
  ASSERT_TRUE(reader.getArrayFieldSize("x", size));
  ASSERT_EQ(reader.getArrayFieldElement("x", 0), nullptr);
}

TEST(UrlParamsReaderTest, NestedObjectMethodsReturnFalse)
{
  const UrlParamsReader reader("x=1");

  EXPECT_TRUE(reader.isNestedObjectField("x"));
  ASSERT_EQ(reader.getNestedObjectField("x"), nullptr);
}

TEST(UrlParamsReaderTest, ConstructFromMap)
{
  const std::map<std::string, std::string> params = {{"x", "1"}, {"name", "test"}};
  const UrlParamsReader reader(params);

  std::optional<int32_t> x;
  std::optional<std::string> name;
  EXPECT_FALSE(reader.getInt32Field("x", x));
  ASSERT_TRUE(x.has_value());
  ASSERT_EQ(x.value(), 1);
  EXPECT_FALSE(reader.getStringField("name", name));
  ASSERT_TRUE(name.has_value());
  ASSERT_EQ(name.value(), "test");
}

// Cross-adapter test: validate the same Address model with all adapters
TEST(CrossAdapterTest, AddressModelValidatesWithAllAdapters)
{
  // Test with JSON (using static API)
  {
    const nlohmann::json addressJson{{"street", "123 Main St"}, {"city", "Springfield"}, {"zipcode", "12345"}};

    const auto [model, error] = AddressValidator::create<boxpp::NlohmannJsonReader>(addressJson.dump());
    EXPECT_TRUE(model != nullptr) << "JSON adapter validation failed: " << error.value_or("");
    EXPECT_FALSE(error.has_value());
  }

  // Test with Protobuf (using static API with ProtobufReader)
  {
    boxpp::testproto::Address addressProto;
    addressProto.set_street("123 Main St");
    addressProto.set_city("Springfield");

    boxpp::ProtobufMessageReader reader(addressProto);
    const auto [model, error] = AddressValidator::create(reader);
    EXPECT_TRUE(model != nullptr) << "Protobuf adapter validation failed: " << error.value_or("");
    EXPECT_FALSE(error.has_value());
  }

  // Test with URL params (using static API)
  {
    const std::string urlParams = "street=123+Main+St&city=Springfield&zipcode=12345";
    const auto [model, error]   = AddressValidator::create<boxpp::UrlParamsReader>(urlParams);
    EXPECT_TRUE(model != nullptr) << "URL params adapter validation failed: " << error.value_or("");
    EXPECT_FALSE(error.has_value());
  }
}

// Test validation failures across all adapters
TEST(CrossAdapterTest, AddressModelFailsValidationWithMissingRequiredFields)
{
  // Test with JSON - missing required 'city'
  {
    const nlohmann::json addressJson{{"street", "123 Main St"}};

    const auto [model, error] = AddressValidator::create<boxpp::NlohmannJsonReader>(addressJson.dump());
    EXPECT_TRUE(model == nullptr) << "JSON adapter should fail without 'city'";
    EXPECT_TRUE(error.has_value());
    EXPECT_NE(error.value().find("[city]"), std::string::npos);
  }

  // Test with Protobuf - missing required 'city'
  {
    boxpp::testproto::Address addressProto;
    addressProto.set_street("123 Main St");
    // city not set

    boxpp::ProtobufMessageReader reader(addressProto);
    const auto [model, error] = AddressValidator::create(reader);
    EXPECT_TRUE(model == nullptr) << "Protobuf adapter should fail without 'city'";
    EXPECT_TRUE(error.has_value());
    EXPECT_NE(error.value().find("[city]"), std::string::npos);
  }

  // Test with URL params - missing required 'city'
  {
    const std::string urlParams = "street=123+Main+St";
    const auto [model, error]   = AddressValidator::create<boxpp::UrlParamsReader>(urlParams);
    EXPECT_TRUE(model == nullptr) << "URL params adapter should fail without 'city'";
    EXPECT_TRUE(error.has_value());
    EXPECT_NE(error.value().find("[city]"), std::string::npos);
  }
}

// Test validation failures for invalid zipcode
TEST(CrossAdapterTest, AddressModelFailsValidationWithInvalidZipcode)
{
  // Test with JSON - invalid zipcode format
  {
    const nlohmann::json addressJson{{"street", "123 Main St"}, {"city", "Springfield"}, {"zipcode", "invalid"}};

    const auto [model, error] = AddressValidator::create<boxpp::NlohmannJsonReader>(addressJson.dump());
    EXPECT_TRUE(model == nullptr) << "JSON adapter should fail with invalid zipcode";
    EXPECT_TRUE(error.has_value());
    EXPECT_NE(error.value().find("[zipcode]"), std::string::npos);
  }

  // Test with Protobuf - invalid zipcode format
  {
    boxpp::testproto::Address addressProto;
    addressProto.set_street("123 Main St");
    addressProto.set_city("Springfield");
    addressProto.set_zipcode("invalid");

    boxpp::ProtobufMessageReader reader(addressProto);
    const auto [model, error] = AddressValidator::create(reader);
    EXPECT_TRUE(model == nullptr) << "Protobuf adapter should fail with invalid zipcode";
    EXPECT_TRUE(error.has_value());
    EXPECT_NE(error.value().find("[zipcode]"), std::string::npos);
  }

  // Test with URL params - invalid zipcode format
  {
    const std::string urlParams = "street=123+Main+St&city=Springfield&zipcode=invalid";
    const auto [model, error]   = AddressValidator::create<boxpp::UrlParamsReader>(urlParams);
    EXPECT_TRUE(model == nullptr) << "URL params adapter should fail with invalid zipcode";
    EXPECT_TRUE(error.has_value());
    EXPECT_NE(error.value().find("[zipcode]"), std::string::npos);
  }
}

// Test street validation across all adapters
TEST(CrossAdapterTest, AddressModelFailsValidationWithTooShortStreet)
{
  // Test with JSON - street too short
  {
    const nlohmann::json addressJson{{"street", "AB"}, // Less than 3 characters
                                     {"city", "Springfield"}};

    const auto [model, error] = AddressValidator::create<boxpp::NlohmannJsonReader>(addressJson.dump());
    EXPECT_TRUE(model == nullptr) << "JSON adapter should fail with street < 3 chars";
    EXPECT_TRUE(error.has_value());
    EXPECT_NE(error.value().find("[street]"), std::string::npos);
  }

  // Test with Protobuf - street too short
  {
    boxpp::testproto::Address addressProto;
    addressProto.set_street("AB"); // Less than 3 characters
    addressProto.set_city("Springfield");

    boxpp::ProtobufMessageReader reader(addressProto);
    const auto [model, error] = AddressValidator::create(reader);
    EXPECT_TRUE(model == nullptr) << "Protobuf adapter should fail with street < 3 chars";
    EXPECT_TRUE(error.has_value());
    EXPECT_NE(error.value().find("[street]"), std::string::npos);
  }

  // Test with URL params - street too short
  {
    const std::string urlParams = "street=AB&city=Springfield";
    const auto [model, error]   = AddressValidator::create<boxpp::UrlParamsReader>(urlParams);
    EXPECT_TRUE(model == nullptr) << "URL params adapter should fail with street < 3 chars";
    EXPECT_TRUE(error.has_value());
    EXPECT_NE(error.value().find("[street]"), std::string::npos);
  }
}

TEST(UrlParamsReaderTest, ParsesPathParameters)
{
  // Path pattern: /balance/{playerId}
  // Actual path:  /balance/123
  const UrlParamsReader reader("/balance/{playerId}", "/balance/123", "");

  std::optional<int64_t> playerId;
  EXPECT_FALSE(reader.getInt64Field("playerId", playerId));
  ASSERT_TRUE(playerId.has_value());
  ASSERT_EQ(playerId.value(), 123);
}

TEST(UrlParamsReaderTest, ParsesPathParametersWithQueryString)
{
  // Path pattern: /users/{userId}/orders/{orderId}
  // Actual path:  /users/42/orders/999
  // Query string: status=active&limit=10
  const UrlParamsReader reader("/users/{userId}/orders/{orderId}", "/users/42/orders/999", "status=active&limit=10");

  std::optional<int64_t> userId, orderId, limit;
  std::optional<std::string> status;

  EXPECT_FALSE(reader.getInt64Field("userId", userId));
  ASSERT_TRUE(userId.has_value());
  ASSERT_EQ(userId.value(), 42);

  EXPECT_FALSE(reader.getInt64Field("orderId", orderId));
  ASSERT_TRUE(orderId.has_value());
  ASSERT_EQ(orderId.value(), 999);

  EXPECT_FALSE(reader.getStringField("status", status));
  ASSERT_TRUE(status.has_value());
  ASSERT_EQ(status.value(), "active");

  EXPECT_FALSE(reader.getInt64Field("limit", limit));
  ASSERT_TRUE(limit.has_value());
  ASSERT_EQ(limit.value(), 10);
}

TEST(UrlParamsReaderTest, ParsesPathParametersWithUrlEncodedValues)
{
  // Path with URL-encoded value
  const UrlParamsReader reader("/search/{query}", "/search/hello%20world", "");

  std::optional<std::string> query;
  EXPECT_FALSE(reader.getStringField("query", query));
  ASSERT_TRUE(query.has_value());
  ASSERT_EQ(query.value(), "hello world");
}
