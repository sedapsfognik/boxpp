// boxpp/service/rmq/RmqDispatch.hpp — how a RabbitMQ queue picks the handler of a
// message: the value of its family's field in the body, as JSON text.

#include <boxpp/service/rmq/RmqDispatch.hpp>
#include <gtest/gtest.h>

using boxpp::rmqDiscriminator;

TEST(RmqDispatchTest, AnIntegerFamily)
{
  const auto d = rmqDiscriminator(R"({"type_id": 2, "note": {"text": "hi"}})", "type_id");
  ASSERT_TRUE(d.value.has_value()) << d.error;
  EXPECT_EQ(*d.value, "2"); // the generated discriminator of `type_id: {const: 2}`
}

TEST(RmqDispatchTest, AStringFamily)
{
  const auto d = rmqDiscriminator(R"({"event": "note_stored", "note": {}})", "event");
  ASSERT_TRUE(d.value.has_value()) << d.error;
  EXPECT_EQ(*d.value, "\"note_stored\""); // `event: {const: note_stored}`
}

TEST(RmqDispatchTest, AnIntegerAndItsStringAreDifferentValues)
{
  EXPECT_EQ(*rmqDiscriminator(R"({"type_id": "2"})", "type_id").value, "\"2\"");
  EXPECT_EQ(*rmqDiscriminator(R"({"type_id": -1})", "type_id").value, "-1");
}

TEST(RmqDispatchTest, NoValue)
{
  EXPECT_NE(rmqDiscriminator("not json", "type_id").error.find("not a JSON object"), std::string::npos);
  EXPECT_NE(rmqDiscriminator("[1]", "type_id").error.find("not a JSON object"), std::string::npos);
  EXPECT_NE(rmqDiscriminator(R"({"text": "x"})", "type_id").error.find("'type_id' is missing"), std::string::npos);
  for (const char* body : {R"({"type_id": 1.5})", R"({"type_id": null})", R"({"type_id": {}})", R"({"type_id": true})"})
  {
    const auto d = rmqDiscriminator(body, "type_id");
    EXPECT_FALSE(d.value.has_value()) << body;
    EXPECT_NE(d.error.find("must be an integer or a string"), std::string::npos) << body;
  }
}
