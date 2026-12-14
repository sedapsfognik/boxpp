#pragma once

// Checked nlohmann::json access for tests (.claude/rules/cpp-code.md, "No crash"): no
// operator[], which inserts into a mutable object and is undefined on a const one.

#include <string>

#include <nlohmann/json.hpp>

namespace boxpp::test
{

/// A copy of member `key` of `object`, or a discarded value when `object` isn't an object or
/// has no such member. A discarded value equals nothing, so `EXPECT_EQ(memberOf(j, "k"), v)`
/// fails on a missing member, whatever `v` is.
nlohmann::json memberOf(const nlohmann::json& object, const std::string& key);

/// Sets member `key` of `object` to `value`, replacing one already there (what
/// `object[key] = value` does). A null `object` becomes an object; `object` is one otherwise.
void setMember(nlohmann::json& object, const std::string& key, nlohmann::json value);

} // namespace boxpp::test
