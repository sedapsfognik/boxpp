#include "ledger/templates/Common.hpp"

#include "AccountValidator.hpp"
#include "JournalEntryDraftValidator.hpp"
#include "JournalEntryLinkValidator.hpp"
#include "MoneyConfigValidator.hpp"
#include "TransferLineValidator.hpp"
#include "generated/cpp/types/AccountRef.hpp"

namespace ledger::templates
{

namespace
{

// A link of `type` from the text of a typed id that fits a LinkRef (a RefId, a uuid, a journal
// entry's id: never empty, never longer than 128).
JournalEntryLink linkOf(const LinkType type, const std::string& text) noexcept
{
  return link(type, certain(LinkRef::create(text), "a link ref"));
}

} // namespace

MoneyConfig moneyConfigOf(const MoneyType moneyType, const Currency currency) noexcept
{
  return certain(MoneyConfigValidator::create({
                   .money_type_id = moneyType,
                   .currency_id   = currency,
                 }),
                 "a money config");
}

TransferLine transfer(const Account& fromAccount, const Account& toAccount, const PositiveCents& amount, const std::optional<GroupRef>& group) noexcept
{
  return certain(TransferLineValidator::create({
                   .from      = fromAccount,
                   .to        = toAccount,
                   .amount    = amount,
                   .group_ref = group,
                 }),
                 "a transfer");
}

Result<TransferLine> transfer(const Account& fromAccount, const Account& toAccount, const Amount amount, const std::optional<GroupRef>& group) noexcept
{
  const auto moved = made(PositiveCents::create(amount));
  if (!moved.value)
  {
    return Result<TransferLine>::fail("transfer of " + std::to_string(amount) + " (" + toText(fromAccount) + " -> " + toText(toAccount) + "): " + moved.error);
  }
  return Result<TransferLine>::of(transfer(fromAccount, toAccount, *moved.value, group));
}

PositiveCents one() noexcept
{
  return certain(PositiveCents::create(1), "one");
}

Result<std::optional<TransferLine>>
transferIfAny(const Account& fromAccount, const Account& toAccount, const Amount amount, const std::optional<GroupRef>& group) noexcept
{
  using R = Result<std::optional<TransferLine>>;
  if (amount == 0)
  {
    return R::of(std::nullopt);
  }
  const auto line = transfer(fromAccount, toAccount, amount, group);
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

JournalEntryLink link(const LinkType type, const LinkRef& ref) noexcept
{
  return certain(JournalEntryLinkValidator::create({
                   .type_id = type,
                   .ref     = ref,
                 }),
                 "a link");
}

JournalEntryLink paymentTransactionLink(const boxpp::Uuid& transactionId) noexcept
{
  return linkOf(LinkType::PaymentTransaction, transactionId.value());
}

JournalEntryLink paymentTransactionStateLink(const RefId& stateRowId) noexcept
{
  return linkOf(LinkType::PaymentTransactionState, stateRowId.value());
}

JournalEntryLink gameSessionLink(const RefId& tableId) noexcept
{
  return linkOf(LinkType::GameSession, tableId.value());
}

JournalEntryLink gameRoundLink(const RefId& roundId) noexcept
{
  return linkOf(LinkType::GameRound, roundId.value());
}

JournalEntryLink competitionLink(const RefId& tournamentId) noexcept
{
  return linkOf(LinkType::Competition, tournamentId.value());
}

JournalEntryLink aggregatorTxLink(const RefId& aggregatorTxId) noexcept
{
  return linkOf(LinkType::AggregatorTx, aggregatorTxId.value());
}

JournalEntryLink providerTxLink(const RefId& providerTxId) noexcept
{
  return linkOf(LinkType::ProviderTx, providerTxId.value());
}

JournalEntryLink bonusLink(const RefId& bonusId) noexcept
{
  return linkOf(LinkType::Bonus, bonusId.value());
}

JournalEntryLink restoreRunLink(const RefId& restoreRunId) noexcept
{
  return linkOf(LinkType::RestoreRun, restoreRunId.value());
}

JournalEntryLink campaignLink(const RefId& campaignId) noexcept
{
  return linkOf(LinkType::Campaign, campaignId.value());
}

JournalEntryLink journalEntryLink(const JournalEntryId& journalEntryId) noexcept
{
  return linkOf(LinkType::JournalEntry, std::to_string(journalEntryId.value()));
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

} // namespace ledger::templates
