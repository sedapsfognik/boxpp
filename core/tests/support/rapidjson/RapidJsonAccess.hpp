#pragma once

// Checked RapidJSON access for tests (.claude/rules/cpp-code.md, "No crash"): RapidJSON's
// operator[] and Get*() assert (or are undefined) on a missing member, an index past the end
// or the wrong type. Each helper takes the pointer the previous one returned, so a lookup
// chains, and a miss anywhere is nullptr / nullopt, which an EXPECT then reports.

#include <cstdint>
#include <optional>

#include <rapidjson/document.h>

namespace boxpp::test
{

/// Member `key` of `value`, or nullptr when `value` is null, isn't an object or has no such
/// member.
const rapidjson::Value* memberOf(const rapidjson::Value* value, const char* key) noexcept;

/// Element `index` of `value`, or nullptr when `value` is null, isn't an array or is shorter.
const rapidjson::Value* elementOf(const rapidjson::Value* value, std::uint64_t index) noexcept;

/// The string, or nullptr when `value` is null or isn't a string (EXPECT_STREQ reports it).
const char* stringOf(const rapidjson::Value* value) noexcept;

std::optional<std::int64_t> int64Of(const rapidjson::Value* value) noexcept;

std::optional<std::uint64_t> uint64Of(const rapidjson::Value* value) noexcept;

std::optional<double> doubleOf(const rapidjson::Value* value) noexcept;

std::optional<bool> boolOf(const rapidjson::Value* value) noexcept;

} // namespace boxpp::test
