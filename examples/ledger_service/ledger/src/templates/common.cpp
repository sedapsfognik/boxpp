#include "ledger/templates/common.h"

#include "AccountValidator.hpp"
#include "JournalEntryDraftValidator.hpp"
#include "JournalEntryLinkValidator.hpp"
#include "MoneyConfigValidator.hpp"
#include "TransferLineValidator.hpp"
#include "generated/cpp/types/AccountRef.hpp"
#include "generated/cpp/types/LinkRef.hpp"

namespace ledger::templates
{

MoneyConfig moneyOf(const MoneyType moneyType, const Currency currency) noexcept
{
  return certain(MoneyConfigValidator::create({
                   .money_type_id = moneyType,
                   .currency_id   = currency,
                 }),
                 "a money config");
}

Result<Account> account(const AccountType type, const OwnerId& owner, const MoneyConfig& money, const std::string& ref) noexcept
{
  const auto accountRef = made(ledger_api::AccountRef::create(ref));
  if (!accountRef.value)
  {
    return Result<Account>::fail("account ref " + ref + ": " + accountRef.error);
  }
  return made(AccountValidator::create({
    .money_type_id = money.money_type_id(),
    .currency_id   = money.currency_id(),
    .type_id       = type,
    .owner_id      = owner,
    .ref           = *accountRef.value,
  }));
}

Result<Account> playerAccount(const AccountType type, const PlayerId& player, const MoneyConfig& money, const std::string& ref) noexcept
{
  const auto owner = made(OwnerId::create(player.value()));
  if (!owner.value)
  {
    return Result<Account>::fail("player " + std::to_string(player.value()) + ": " + owner.error);
  }
  return account(type, *owner.value, money, ref);
}

Result<Account> houseAccount(const AccountType type, const MoneyConfig& money, const std::string& ref) noexcept
{
  const auto owner = made(OwnerId::create(0));
  if (!owner.value)
  {
    return Result<Account>::fail("the house: " + owner.error);
  }
  return account(type, *owner.value, money, ref);
}

Result<TransferLine> transfer(const Account& from, const Account& to, const Amount amount, const std::optional<GroupRef>& group) noexcept
{
  const auto moved = made(PositiveCents::create(amount));
  if (!moved.value)
  {
    return Result<TransferLine>::fail("transfer of " + std::to_string(amount) + " (" + toText(from) + " -> " + toText(to) + "): " + moved.error);
  }
  return made(TransferLineValidator::create({
    .from      = from,
    .to        = to,
    .amount    = *moved.value,
    .group_ref = group,
  }));
}

Result<TransferLine> transfer(const Result<Account>& from, const Result<Account>& to, const Amount amount, const std::optional<GroupRef>& group) noexcept
{
  if (!from.value || !to.value)
  {
    return Result<TransferLine>::fail(from.value ? to.error : from.error);
  }
  return transfer(*from.value, *to.value, amount, group);
}

Result<std::optional<TransferLine>> transferIfAny(const Account& from, const Account& to, const Amount amount, const std::optional<GroupRef>& group) noexcept
{
  using R = Result<std::optional<TransferLine>>;
  if (amount == 0)
  {
    return R::of(std::nullopt);
  }
  const auto line = transfer(from, to, amount, group);
  return line.value ? R::of(*line.value) : R::fail(line.error);
}

Plan moves(std::initializer_list<Result<std::optional<TransferLine>>> transfers, std::vector<Account> closeAfter) noexcept
{
  std::vector<TransferLine> lines;
  lines.reserve(transfers.size());
  for (const auto& t : transfers)
  {
    if (!t.value)
    {
      return rejected(t.error);
    }
    if (*t.value)
    {
      lines.push_back(**t.value);
    }
  }
  return planned(std::move(lines), std::move(closeAfter));
}

Result<JournalEntryLink> link(const LinkType type, const std::string& ref) noexcept
{
  const auto linkRef = made(ledger_api::LinkRef::create(ref));
  if (!linkRef.value)
  {
    return Result<JournalEntryLink>::fail("link " + ledger_api::toStringStd(type) + " " + ref + ": " + linkRef.error);
  }
  return made(JournalEntryLinkValidator::create({
    .type_id = type,
    .ref     = *linkRef.value,
  }));
}

Result<JournalEntrySpec> spec(const JournalEntryDraft::Fields& fields, Planner planner) noexcept
{
  const auto draft = made(JournalEntryDraftValidator::create(fields));
  if (!draft.value)
  {
    return Result<JournalEntrySpec>::fail("journal entry: " + draft.error);
  }
  return Result<JournalEntrySpec>::of(JournalEntrySpec(*draft.value, std::move(planner)));
}

std::string shardOf(const std::string& id, const std::uint32_t shards) noexcept
{
  if (shards <= 1)
  {
    return "0";
  }
  std::uint64_t h = 1469598103934665603ULL;
  for (const std::uint8_t c : id)
  {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return std::to_string(h % shards);
}

} // namespace ledger::templates
