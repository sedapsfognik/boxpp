// A family of messages: spec/models/TableMessage.yaml declares
// `type_id: {type: u32, unique: override}`; JoinTable.yaml and LeaveTable.yaml
// derive from it and fix it with `const: 1` / `const: 2`. A const field is a
// constant of the model (kTypeId, a static type_id()), not a member: reading
// may leave it out, and when given it must be the constant; writing includes it.

#include "models/GreetValidator.hpp"
#include "models/JoinTableValidator.hpp"
#include "models/LeaveTableValidator.hpp"
#include "models/TableMessageValidator.hpp"

#include <cstdint>

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <string_view>
#include <type_traits>

static_assert(JoinTable::kTypeId == 1);
static_assert(LeaveTable::kTypeId == 2);
static_assert(JoinTable::type_id() == 1);
static_assert(std::is_same_v<decltype(JoinTable::kTypeId), const std::uint32_t>);
// The family base leaves it open: an ordinary field there.
static_assert(std::is_same_v<decltype(std::declval<TableMessage>().type_id()), std::uint32_t>);
// A string family (BotCommand.yaml, the Telegram kind): the const is a string_view.
static_assert(Greet::kCommand == "greet");
static_assert(std::is_same_v<decltype(Greet::command()), std::string_view>);

namespace
{

template<typename Validator>
auto fromJson(const nlohmann::json& j)
{
  return Validator::template create<boxpp::NlohmannJsonReader>(j.dump());
}

} // namespace

TEST(MessageFamiliesTest, TheConstMayBeLeftOut)
{
  const auto [join, err] = fromJson<JoinTableValidator>({{"seat", 3}});
  ASSERT_TRUE(join) << err.value_or("");
  EXPECT_EQ(join->type_id(), 1u);
  EXPECT_EQ(join->seat(), 3u);
}

TEST(MessageFamiliesTest, WhenGivenTheConstMustMatch)
{
  const auto [ok, okErr] = fromJson<JoinTableValidator>({{"type_id", 1}, {"seat", 3}});
  EXPECT_TRUE(ok) << okErr.value_or("");

  const auto [bad, err] = fromJson<JoinTableValidator>({{"type_id", 2}, {"seat", 3}});
  EXPECT_FALSE(bad);
  ASSERT_TRUE(err.has_value());
  EXPECT_NE(err->find("[type_id] must be 1"), std::string::npos) << *err;
}

TEST(MessageFamiliesTest, AMessageWithOnlyTheConst)
{
  const auto [leave, err] = fromJson<LeaveTableValidator>(nlohmann::json::object());
  ASSERT_TRUE(leave) << err.value_or("");
  const auto written = LeaveTableValidator::write<nlohmann::json>(*leave, "application/json");
  ASSERT_FALSE(written.error.has_value()) << *written.error;
  EXPECT_EQ(*written.data, (nlohmann::json{{"type_id", 2}}));
}

TEST(MessageFamiliesTest, WritesTheConst)
{
  const auto [join, err] = fromJson<JoinTableValidator>({{"seat", 3}});
  ASSERT_TRUE(join) << err.value_or("");
  const auto written = JoinTableValidator::write<nlohmann::json>(*join, "application/json");
  ASSERT_FALSE(written.error.has_value()) << *written.error;
  EXPECT_EQ(*written.data, (nlohmann::json{{"type_id", 1}, {"seat", 3}}));
}

TEST(MessageFamiliesTest, UpcastToTheFamilyCarriesTheConst)
{
  const auto [join, err] = fromJson<JoinTableValidator>({{"seat", 3}});
  ASSERT_TRUE(join) << err.value_or("");
  const auto base = JoinTableValidator::toTableMessage(*join);
  ASSERT_TRUE(base);
  EXPECT_EQ(base->type_id(), 1u);
}

TEST(MessageFamiliesTest, AStringConst)
{
  const auto [greet, err] = fromJson<GreetValidator>({{"name", "Ann"}});
  ASSERT_TRUE(greet) << err.value_or("");
  EXPECT_EQ(greet->command(), "greet");

  const auto [bad, badErr] = fromJson<GreetValidator>({{"command", "wave"}, {"name", "Ann"}});
  EXPECT_FALSE(bad);
  ASSERT_TRUE(badErr.has_value());
  EXPECT_NE(badErr->find("[command] must be greet"), std::string::npos) << *badErr;

  const auto written = GreetValidator::write<nlohmann::json>(*greet, "application/json");
  ASSERT_FALSE(written.error.has_value()) << *written.error;
  EXPECT_EQ(*written.data, (nlohmann::json{{"command", "greet"}, {"name", "Ann"}}));

  const auto base = GreetValidator::toBotCommand(*greet);
  ASSERT_TRUE(base);
  EXPECT_EQ(base->command(), "greet");
}
