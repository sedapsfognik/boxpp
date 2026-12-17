#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include <boxpp/service/HandlerGuard.hpp>
#include <gtest/gtest.h>

namespace
{

// The handler boundary: what a handler returns passes through; what escapes it becomes the
// transport's error (onError), never a stop of the process.

TEST(HandlerGuardTest, ReturnsTheHandlersResult)
{
  const std::string result = boxpp::guardHandler(
    "test",
    "ok",
    []
    {
      return std::string("done");
    },
    [](const std::string& what) noexcept
    {
      return "error: " + what;
    });

  EXPECT_EQ(result, "done");
}

TEST(HandlerGuardTest, AnExceptionBecomesTheTransportsError)
{
  // A standard call that throws (std::vector::at past the end): the guard's onError receives
  // what() — logged by the guard, never sent.
  bool gotTheMessage       = false;
  const std::string result = boxpp::guardHandler(
    "test",
    "throws",
    []() -> std::string
    {
      const std::vector<std::int32_t> none;
      return std::to_string(none.at(1));
    },
    [&gotTheMessage](const std::string& what) noexcept
    {
      gotTheMessage = !what.empty();
      return std::string("error");
    });

  EXPECT_EQ(result, "error");
  EXPECT_TRUE(gotTheMessage);
}

TEST(HandlerGuardTest, AMissedAtIsCaughtToo)
{
  const std::string result = boxpp::guardHandler(
    "test",
    "at",
    []() -> std::string
    {
      const std::string empty;
      return std::string(1, empty.at(3)); // a bug in a handler: one request fails, not the service
    },
    [](const std::string&) noexcept
    {
      return std::string("500");
    });

  EXPECT_EQ(result, "500");
}

} // namespace
