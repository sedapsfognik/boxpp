// The "terminal" flag of a stored Risk Manager review (today's TransactionResponseUtils.cpp:12-101).

#include "logic/withdrawals/TerminalResponse.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace
{

using billing::withdrawals::isTerminalRiskResponse;

std::string getTextOf(const nlohmann::json& value)
{
  return value.dump();
}

} // namespace

TEST(TerminalResponseTest, FlagForms)
{
  EXPECT_TRUE(isTerminalRiskResponse(std::string(R"({"terminal":true})")));
  EXPECT_TRUE(isTerminalRiskResponse(std::string(R"({"terminal":1})")));
  EXPECT_TRUE(isTerminalRiskResponse(std::string(R"({"terminal":-3})")));
  EXPECT_TRUE(isTerminalRiskResponse(std::string(R"({"terminal":"TRUE"})")));
  EXPECT_TRUE(isTerminalRiskResponse(std::string(R"({"terminal":"1"})")));
  EXPECT_FALSE(isTerminalRiskResponse(std::string(R"({"terminal":false})")));
  EXPECT_FALSE(isTerminalRiskResponse(std::string(R"({"terminal":0})")));
  EXPECT_FALSE(isTerminalRiskResponse(std::string(R"({"terminal":"yes"})")));
  EXPECT_FALSE(isTerminalRiskResponse(std::string(R"({"terminal":null})")));
  EXPECT_FALSE(isTerminalRiskResponse(std::string(R"({"stage":"risk_manager_review"})")));
}

TEST(TerminalResponseTest, NothingOrNotJson)
{
  EXPECT_FALSE(isTerminalRiskResponse(std::nullopt));
  EXPECT_FALSE(isTerminalRiskResponse(std::string()));
  EXPECT_FALSE(isTerminalRiskResponse(std::string("looks fine")));
  EXPECT_FALSE(isTerminalRiskResponse(std::string("true")));
}

TEST(TerminalResponseTest, OneElementArraysAreUnwrapped)
{
  EXPECT_TRUE(isTerminalRiskResponse(std::string(R"([{"terminal":true}])")));
  EXPECT_TRUE(isTerminalRiskResponse(std::string(R"([[{"terminal":true}]])")));
  EXPECT_FALSE(isTerminalRiskResponse(std::string(R"([{"terminal":true},{"terminal":true}])")));
  EXPECT_FALSE(isTerminalRiskResponse(std::string("[]")));
}

TEST(TerminalResponseTest, SerialisedStringsUpToDepthTwo)
{
  const nlohmann::json envelope = nlohmann::json::object({{"terminal", true}});
  const std::string textOf      = getTextOf(nlohmann::json(getTextOf(envelope)));
  const std::string twice       = getTextOf(nlohmann::json(textOf));
  const std::string thrice      = getTextOf(nlohmann::json(twice));
  EXPECT_TRUE(isTerminalRiskResponse(textOf));
  EXPECT_TRUE(isTerminalRiskResponse(twice));
  EXPECT_FALSE(isTerminalRiskResponse(thrice));
}
