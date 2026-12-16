#include "ledger/storage/detail/PostgresColumns.hpp"

#include <limits>

namespace ledger::pg
{

std::int64_t asBigint(const std::uint64_t value) noexcept
{
  constexpr std::uint64_t max = std::numeric_limits<std::int64_t>::max();
  return value > max ? std::numeric_limits<std::int64_t>::max() : static_cast<std::int64_t>(value);
}

template<class StrongNumber>
std::int64_t asBigint(const StrongNumber& value) noexcept
{
  return asBigint(std::uint64_t{value.value()});
}

std::vector<std::int64_t> asBigints(const std::vector<AccountId>& ids) noexcept
{
  std::vector<std::int64_t> bigints;
  bigints.reserve(ids.size());
  for (const AccountId& id : ids)
  {
    bigints.push_back(asBigint(id));
  }

  return bigints;
}

template<class StrongNumber>
std::int64_t exclusiveLowerBound(const std::optional<StrongNumber>& value) noexcept
{
  return value ? asBigint(*value) : std::int64_t{-1};
}

template<class Enum>
std::int64_t enumAsBigint(const Enum value) noexcept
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
  return id ? sqlpp::value_or_null(asBigint(*id)) : sqlpp::value_or_null<sqlpp::integer>(sqlpp::null);
}

// The strong numbers the ledger's tables store.
template std::int64_t asBigint(const AccountId&) noexcept;
template std::int64_t asBigint(const JournalEntryId&) noexcept;
template std::int64_t asBigint(const TransferId&) noexcept;
template std::int64_t asBigint(const OwnerId&) noexcept;
template std::int64_t asBigint(const Seq&) noexcept;

template std::int64_t exclusiveLowerBound(const std::optional<AccountId>&) noexcept;
template std::int64_t exclusiveLowerBound(const std::optional<JournalEntryId>&) noexcept;
template std::int64_t exclusiveLowerBound(const std::optional<Seq>&) noexcept;

// The enums the ledger's tables store.
template std::int64_t enumAsBigint(AccountStatus) noexcept;
template std::int64_t enumAsBigint(AccountType) noexcept;
template std::int64_t enumAsBigint(Currency) noexcept;
template std::int64_t enumAsBigint(LedgerOperation) noexcept;
template std::int64_t enumAsBigint(LinkType) noexcept;
template std::int64_t enumAsBigint(MoneyType) noexcept;
template std::int64_t enumAsBigint(OwnerType) noexcept;
template std::int64_t enumAsBigint(AccountRefType) noexcept;
template std::int64_t enumAsBigint(UpdateBalanceReason) noexcept;

// The strong texts the ledger's tables store.
template sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<Actor>&);
template sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<Comment>&);
template sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<GroupRef>&);
template sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<IdempotencyKey>&);

} // namespace ledger::pg
