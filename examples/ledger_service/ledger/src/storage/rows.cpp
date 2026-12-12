#include "ledger/storage/rows.h"

#include "AccountRowValidator.hpp"
#include "CheckpointRowValidator.hpp"
#include "EntryLinkValidator.hpp"
#include "JournalEntryRowValidator.hpp"
#include "NewEntryValidator.hpp"
#include "NewTransferValidator.hpp"
#include "PostingRowValidator.hpp"
#include "StoredEntryValidator.hpp"
#include "TransferRowValidator.hpp"
#include "UnitSumValidator.hpp"

#include <utility>

namespace ledger::rows
{

namespace
{

// A strong value from an engine value; the error names the field.
template<class T, class V>
Result<T> typed(const char* field, const V& v) noexcept
{
  auto made = T::create(v);
  if (!made.value)
  {
    return Result<T>::fail(std::string(field) + ": " + made.error.value_or("invalid"));
  }
  return Result<T>::of(std::move(*made.value));
}

// An optional strong value: absent stays absent, present must be valid.
template<class T, class V>
Result<std::optional<T>> typedIfAny(const char* field, const std::optional<V>& v) noexcept
{
  if (!v)
  {
    return Result<std::optional<T>>::of(std::nullopt);
  }
  auto made = typed<T>(field, *v);
  if (!made.value)
  {
    return Result<std::optional<T>>::fail(std::move(made.error));
  }
  return Result<std::optional<T>>::of(std::optional<T>(std::move(*made.value)));
}

// A model from its validator's answer.
template<class M>
Result<std::shared_ptr<const M>> built(boxpp::CreateResult<M> r) noexcept
{
  if (!r.model)
  {
    return Result<std::shared_ptr<const M>>::fail(r.error.value_or("invalid"));
  }
  return Result<std::shared_ptr<const M>>::of(std::shared_ptr<const M>(std::move(r.model)));
}

// The first error of several results, or "" when every one is ok.
template<class... R>
std::string firstError(const R&... results) noexcept
{
  std::string error;
  ((error.empty() && !results.ok() ? (void)(error = results.error) : (void)0), ...);
  return error;
}

} // namespace

Result<AccountRow::CPtr> account(AccountId id, const AccountKey& key, Amount balance, Seq seq, ledger_api::AccountStatus status) noexcept
{
  using R            = Result<AccountRow::CPtr>;
  const auto i       = typed<ledger_api::AccountId>("id", id);
  const auto owner   = typed<ledger_api::OwnerId>("owner_id", key.owner);
  const auto ref     = typed<ledger_api::AccountRef>("ref", key.ref);
  const auto held    = typed<ledger_api::Cents>("balance", balance);
  const auto version = typed<ledger_api::Seq>("seq", seq);
  if (!i.value || !owner.value || !ref.value || !held.value || !version.value)
  {
    return R::fail("account " + std::to_string(id) + ": " + firstError(i, owner, ref, held, version));
  }
  return built(
    AccountRowValidator::create(key.unit.moneyType, key.unit.currency, key.type, *owner.value, *ref.value, *held.value, status, *i.value, *version.value));
}

Result<AccountRow::CPtr> withBalance(const AccountRow& a, Amount balance, Seq seq) noexcept
{
  const auto held    = typed<ledger_api::Cents>("balance", balance);
  const auto version = typed<ledger_api::Seq>("seq", seq);
  if (!held.value || !version.value)
  {
    return Result<AccountRow::CPtr>::fail("account " + std::to_string(a.id().value()) + ": " + firstError(held, version));
  }
  return built(
    AccountRowValidator::create(a.money_type(), a.currency(), a.account_type(), a.owner_id(), a.ref(), *held.value, a.status(), a.id(), *version.value));
}

Result<AccountRow::CPtr> withStatus(const AccountRow& a, ledger_api::AccountStatus status) noexcept
{
  return built(AccountRowValidator::create(a.money_type(), a.currency(), a.account_type(), a.owner_id(), a.ref(), a.balance(), status, a.id(), a.seq()));
}

Result<NewEntry::CPtr> newEntry(const JournalEntrySpec& spec, const std::string& requestHash, std::optional<JournalEntryId> reverses) noexcept
{
  using R             = Result<NewEntry::CPtr>;
  const auto version  = typed<ledger_api::TemplateVersion>("template_version", spec.templ.version);
  const auto service  = typed<ledger_api::ServiceName>("service", spec.service);
  const auto key      = typedIfAny<ledger_api::IdempotencyKey>("idempotency_key", spec.idempotencyKey);
  const auto reversed = typedIfAny<ledger_api::EntryId>("reverses_entry_id", reverses);
  const auto actor    = typedIfAny<ledger_api::Actor>("actor", spec.actor);
  const auto comment  = typedIfAny<ledger_api::Comment>("comment", spec.comment);
  const auto hash     = typed<ledger_api::RequestHash>("request_hash", requestHash);
  if (!version.value || !service.value || !key.value || !reversed.value || !actor.value || !comment.value || !hash.value)
  {
    return R::fail("journal entry: " + firstError(version, service, key, reversed, actor, comment, hash));
  }
  return built(NewEntryValidator::create(
    spec.templ.id, *version.value, spec.reason, *service.value, *key.value, *reversed.value, *actor.value, *comment.value, *hash.value, spec.metadataJson));
}

Result<JournalEntryRow::CPtr> journalEntry(JournalEntryId id, const NewEntry& e) noexcept
{
  const auto i = typed<ledger_api::EntryId>("id", id);
  if (!i.value)
  {
    return Result<JournalEntryRow::CPtr>::fail("journal entry: " + i.error);
  }
  return built(JournalEntryRowValidator::create(e.journal_template(),
                                                e.template_version(),
                                                e.reason(),
                                                e.service(),
                                                e.idempotency_key(),
                                                e.reverses_entry_id(),
                                                e.actor(),
                                                e.comment(),
                                                e.request_hash(),
                                                e.metadata(),
                                                *i.value));
}

Result<StoredEntry::CPtr> storedEntry(const JournalEntryRow& e,
                                      const std::vector<EntryLink>& links,
                                      const std::vector<TransferRow>& transfers,
                                      const std::vector<PostingRow>& postings) noexcept
{
  return built(StoredEntryValidator::create(e.journal_template(),
                                            e.template_version(),
                                            e.reason(),
                                            e.service(),
                                            e.idempotency_key(),
                                            e.reverses_entry_id(),
                                            e.actor(),
                                            e.comment(),
                                            e.request_hash(),
                                            e.metadata(),
                                            e.id(),
                                            links,
                                            transfers,
                                            postings));
}

Result<EntryLink::CPtr> entryLink(const Link& l) noexcept
{
  const auto ref = typed<ledger_api::LinkRef>("ref", l.ref);
  if (!ref.value)
  {
    return Result<EntryLink::CPtr>::fail("link: " + ref.error);
  }
  return built(EntryLinkValidator::create(l.type, *ref.value));
}

Result<NewTransfer::CPtr> newTransfer(JournalEntryId entry, AccountId from, AccountId to, Amount amount, const std::optional<std::string>& groupRef) noexcept
{
  const auto e = typed<ledger_api::EntryId>("entry_id", entry);
  const auto f = typed<ledger_api::AccountId>("from_account_id", from);
  const auto t = typed<ledger_api::AccountId>("to_account_id", to);
  const auto a = typed<ledger_api::PositiveCents>("amount", amount);
  const auto g = typedIfAny<ledger_api::GroupRef>("group_ref", groupRef);
  if (!e.value || !f.value || !t.value || !a.value || !g.value)
  {
    return Result<NewTransfer::CPtr>::fail("transfer: " + firstError(e, f, t, a, g));
  }
  return built(NewTransferValidator::create(*e.value, *f.value, *t.value, *a.value, *g.value));
}

Result<TransferRow::CPtr> transfer(TransferId id, const NewTransfer& t) noexcept
{
  const auto i = typed<ledger_api::TransferId>("id", id);
  if (!i.value)
  {
    return Result<TransferRow::CPtr>::fail("transfer: " + i.error);
  }
  return built(TransferRowValidator::create(t.entry_id(), t.from_account_id(), t.to_account_id(), t.amount(), t.group_ref(), *i.value));
}

Result<PostingRow::CPtr> posting(JournalEntryId entry, TransferId transfer, AccountId account, Seq seq, Amount amount, Amount balanceAfter) noexcept
{
  const auto e     = typed<ledger_api::EntryId>("entry_id", entry);
  const auto t     = typed<ledger_api::TransferId>("transfer_id", transfer);
  const auto a     = typed<ledger_api::AccountId>("account_id", account);
  const auto s     = typed<ledger_api::Seq>("seq", seq);
  const auto moved = typed<ledger_api::NonZeroCents>("amount", amount);
  const auto after = typed<ledger_api::Cents>("balance_after", balanceAfter);
  if (!e.value || !t.value || !a.value || !s.value || !moved.value || !after.value)
  {
    return Result<PostingRow::CPtr>::fail("posting " + std::to_string(account) + "/" + std::to_string(seq) + ": " + firstError(e, t, a, s, moved, after));
  }
  return built(PostingRowValidator::create(*e.value, *t.value, *a.value, *s.value, *moved.value, *after.value));
}

Result<UnitSum::CPtr> unitSum(const Unit& unit, Amount sum) noexcept
{
  const auto total = typed<ledger_api::Cents>("sum", sum);
  if (!total.value)
  {
    return Result<UnitSum::CPtr>::fail("sum of " + unit.toString() + ": " + total.error);
  }
  return built(UnitSumValidator::create(unit.moneyType, unit.currency, *total.value));
}

Result<CheckpointRow::CPtr> checkpoint(AccountId account, Seq seq, Amount balance) noexcept
{
  const auto id       = typed<ledger_api::AccountId>("account_id", account);
  const auto verified = typed<ledger_api::Seq>("verified_seq", seq);
  const auto held     = typed<ledger_api::Cents>("verified_balance", balance);
  if (!id.value || !verified.value || !held.value)
  {
    return Result<CheckpointRow::CPtr>::fail("checkpoint of " + std::to_string(account) + ": " + firstError(id, verified, held));
  }
  return built(CheckpointRowValidator::create(*id.value, *verified.value, *held.value));
}

Link link(const EntryLink& l) noexcept
{
  return Link{
    .type = l.link_type(),
    .ref  = l.ref().value(),
  };
}

} // namespace ledger::rows
