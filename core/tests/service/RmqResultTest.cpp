// boxpp/service/rmq/RmqResult.hpp, RmqAck.hpp — which failures a RabbitMQ consumer retries: our storage
// that failed (Unavailable, 503) and a service we depend on that failed (BadGateway, 502) are requeued,
// every other kind is nacked for good.

#include <memory>
#include <string>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/rmq/RmqAck.hpp>
#include <boxpp/service/rmq/RmqResult.hpp>
#include <gtest/gtest.h>

TEST(RmqResultTest, AStorageFailureIsRetried)
{
  const boxpp::RmqAck ack = boxpp::RmqAck::ofError(boxpp::unavailable("deadlock"));
  EXPECT_TRUE(ack.isError());
  EXPECT_TRUE(ack.shouldRequeue());
}

TEST(RmqResultTest, AFailedServiceWeDependOnIsRetried)
{
  const boxpp::RmqAck ack = boxpp::RmqAck::ofError(boxpp::badGateway("HTTP 503: the ledger is down"));
  EXPECT_TRUE(ack.isError());
  EXPECT_TRUE(ack.shouldRequeue());

  const boxpp::RmqResult<std::string> answer = boxpp::RmqResult<std::string>::ofError(boxpp::badGateway("no answer"));
  EXPECT_TRUE(answer.isError());
  EXPECT_TRUE(answer.shouldRequeue());
}

TEST(RmqResultTest, AnyOtherFailureIsNackedForGood)
{
  EXPECT_FALSE(boxpp::RmqAck::ofError(boxpp::badRequest("refused")).shouldRequeue());
  EXPECT_FALSE(boxpp::RmqAck::ofError(boxpp::notFound("no such player")).shouldRequeue());
  EXPECT_FALSE(boxpp::RmqAck::ofError(boxpp::conflict("already finished")).shouldRequeue());
  EXPECT_FALSE(boxpp::RmqAck::ofError(boxpp::internal("a bug")).shouldRequeue());
  EXPECT_TRUE(boxpp::RmqAck::ofError(boxpp::internal("a bug")).isError());
}
