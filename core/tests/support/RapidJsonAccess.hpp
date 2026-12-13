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
inline const rapidjson::Value* memberOf(const rapidjson::Value* const value, const char* const key) noexcept
{
  if (value == nullptr || !value->IsObject())
  {
    return nullptr;
  }
  const auto it = value->FindMember(key);
  return it == value->MemberEnd() ? nullptr : &it->value;
}

/// Element `index` of `value`, or nullptr when `value` is null, isn't an array or is shorter.
inline const rapidjson::Value* elementOf(const rapidjson::Value* const value, const std::uint64_t index) noexcept
{
  if (value == nullptr || !value->IsArray() || index >= static_cast<std::uint64_t>(value->Size()))
  {
    return nullptr;
  }
  return value->Begin() + index;
}

/// The string, or nullptr when `value` is null or isn't a string (EXPECT_STREQ reports it).
inline const char* stringOf(const rapidjson::Value* const value) noexcept
{
  return value != nullptr && value->IsString() ? value->GetString() : nullptr;
}

inline std::optional<std::int64_t> int64Of(const rapidjson::Value* const value) noexcept
{
  return value != nullptr && value->IsInt64() ? std::optional<std::int64_t>(value->GetInt64()) : std::nullopt;
}

inline std::optional<std::uint64_t> uint64Of(const rapidjson::Value* const value) noexcept
{
  return value != nullptr && value->IsUint64() ? std::optional<std::uint64_t>(value->GetUint64()) : std::nullopt;
}

inline std::optional<double> doubleOf(const rapidjson::Value* const value) noexcept
{
  return value != nullptr && value->IsNumber() ? std::optional<double>(value->GetDouble()) : std::nullopt;
}

inline std::optional<bool> boolOf(const rapidjson::Value* const value) noexcept
{
  return value != nullptr && value->IsBool() ? std::optional<bool>(value->GetBool()) : std::nullopt;
}

} // namespace boxpp::test
