#include "ledger/storage/detail/PostgresColumns.hpp"

#include <limits>

namespace ledger::pg
{

std::int64_t big(const std::uint64_t value) noexcept
{
  constexpr std::uint64_t max = std::numeric_limits<std::int64_t>::max();
  return value > max ? std::numeric_limits<std::int64_t>::max() : static_cast<std::int64_t>(value);
}

template<class StrongNumber>
std::int64_t big(const StrongNumber& value) noexcept
{
  return big(std::uint64_t{value.value()});
}

std::vector<std::int64_t> bigs(const std::vector<AccountId>& ids) noexcept
{
  std::vector<std::int64_t> out;
  out.reserve(ids.size());
  for (const auto& id : ids)
  {
    out.push_back(big(id));
  }
  return out;
}

template<class StrongNumber>
std::int64_t after(const std::optional<StrongNumber>& value) noexcept
{
  return value ? big(*value) : std::int64_t{-1};
}

template<class Enum>
std::int64_t col(const Enum value) noexcept
{
  return static_cast<std::int64_t>(ledger_api::toInt(value));
}

sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<std::string>& text)
{
  return text ? sqlpp::value_or_null(*text) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null);
}

template<class StrongText>
sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<StrongText>& text)
{
  return text ? sqlpp::value_or_null(std::string(text->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null);
}

sqlpp::value_or_null_t<sqlpp::integer> idOrNull(const std::optional<JournalEntryId>& id)
{
  return id ? sqlpp::value_or_null(big(*id)) : sqlpp::value_or_null<sqlpp::integer>(sqlpp::null);
}

// The strong numbers the ledger's tables store.
template std::int64_t big(const AccountId&) noexcept;
template std::int64_t big(const JournalEntryId&) noexcept;
template std::int64_t big(const TransferId&) noexcept;
template std::int64_t big(const OwnerId&) noexcept;
template std::int64_t big(const Seq&) noexcept;

template std::int64_t after(const std::optional<AccountId>&) noexcept;
template std::int64_t after(const std::optional<JournalEntryId>&) noexcept;
template std::int64_t after(const std::optional<Seq>&) noexcept;

// The enums the ledger's tables store.
template std::int64_t col(AccountStatus) noexcept;
template std::int64_t col(AccountType) noexcept;
template std::int64_t col(Currency) noexcept;
template std::int64_t col(JournalTemplate) noexcept;
template std::int64_t col(LinkType) noexcept;
template std::int64_t col(MoneyType) noexcept;
template std::int64_t col(OwnerType) noexcept;
template std::int64_t col(RefType) noexcept;
template std::int64_t col(UpdateBalanceReason) noexcept;

// The strong texts the ledger's tables store.
template sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<Actor>&);
template sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<Comment>&);
template sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<GroupRef>&);
template sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<IdempotencyKey>&);

} // namespace ledger::pg
