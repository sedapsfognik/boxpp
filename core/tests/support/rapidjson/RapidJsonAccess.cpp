#include "support/rapidjson/RapidJsonAccess.hpp"

namespace boxpp::test
{

const rapidjson::Value* memberOf(const rapidjson::Value* const value, const char* const key) noexcept
{
  if (value == nullptr || !value->IsObject())
  {
    return nullptr;
  }

  const rapidjson::Value::ConstMemberIterator member = value->FindMember(key);
  return member == value->MemberEnd() ? nullptr : &member->value;
}

const rapidjson::Value* elementOf(const rapidjson::Value* const value, const std::uint64_t index) noexcept
{
  if (value == nullptr || !value->IsArray() || index >= static_cast<std::uint64_t>(value->Size()))
  {
    return nullptr;
  }

  return value->Begin() + index;
}

const char* stringOf(const rapidjson::Value* const value) noexcept
{
  return value != nullptr && value->IsString() ? value->GetString() : nullptr;
}

std::optional<std::int64_t> int64Of(const rapidjson::Value* const value) noexcept
{
  return value != nullptr && value->IsInt64() ? std::optional<std::int64_t>(value->GetInt64()) : std::nullopt;
}

std::optional<std::uint64_t> uint64Of(const rapidjson::Value* const value) noexcept
{
  return value != nullptr && value->IsUint64() ? std::optional<std::uint64_t>(value->GetUint64()) : std::nullopt;
}

std::optional<double> doubleOf(const rapidjson::Value* const value) noexcept
{
  return value != nullptr && value->IsNumber() ? std::optional<double>(value->GetDouble()) : std::nullopt;
}

std::optional<bool> boolOf(const rapidjson::Value* const value) noexcept
{
  return value != nullptr && value->IsBool() ? std::optional<bool>(value->GetBool()) : std::nullopt;
}

} // namespace boxpp::test
