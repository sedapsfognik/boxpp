#include "ledger/storage/rows.h"

#include "AccountRowValidator.hpp"
#include "CheckpointRowValidator.hpp"
#include "EntryLinkValidator.hpp"
#include "JournalEntryRowValidator.hpp"
#include "MoneyConfigValidator.hpp"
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

// A strong value from a raw one; the error names the field.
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

// A model by value (an array field of another model holds its elements by value).
template<class M>
Result<M> valueOf(const Result<std::shared_ptr<const M>>& r) noexcept
{
  if (!r.value || !*r.value)
  {
    return Result<M>::fail(r.error.empty() ? "missing" : r.error);
  }
  return Result<M>::of(**r.value);
}

// The first error of several results, or "" when every one is ok.
template<class... R>
std::string firstError(const R&... results) noexcept
{
  std::string error;
  ((error.empty() && !results.ok() ? (void)(error = results.error) : (void)0), ...);
  return error;
}

template<class T>
std::optional<typename T::value_type> plain(const std::optional<T>& v) noexcept
{
  return v ? std::optional<typename T::value_type>(v->value()) : std::nullopt;
}

// The fields every entry model shares (EntryHeader, then NewEntry's).
struct EntryFields
{
  Result<ledger_api::TemplateVersion> version;
  Result<ledger_api::ServiceName> service;
  Result<std::optional<ledger_api::IdempotencyKey>> idempotencyKey;
  Result<std::optional<ledger_api::EntryId>> reverses;
  Result<std::optional<ledger_api::Actor>> actor;
  Result<std::optional<ledger_api::Comment>> comment;
  Result<ledger_api::RequestHash> requestHash;

  std::string error() const noexcept
  {
    return firstError(version, service, idempotencyKey, reverses, actor, comment, requestHash);
  }
};

template<class E>
EntryFields entryFields(const E& e) noexcept
{
  return EntryFields{
    .version        = typed<ledger_api::TemplateVersion>("template_version", e.templ.version),
    .service        = typed<ledger_api::ServiceName>("service", e.service),
    .idempotencyKey = typedIfAny<ledger_api::IdempotencyKey>("idempotency_key", e.idempotencyKey),
    .reverses       = typedIfAny<ledger_api::EntryId>("reverses", e.reverses),
    .actor          = typedIfAny<ledger_api::Actor>("actor", e.actor),
    .comment        = typedIfAny<ledger_api::Comment>("comment", e.comment),
    .requestHash    = typed<ledger_api::RequestHash>("request_hash", e.requestHash),
  };
}

} // namespace

Result<ledger_api::AccountId> accountId(AccountId id) noexcept
{
  return typed<ledger_api::AccountId>("account id", id);
}

Result<ledger_api::EntryId> entryId(JournalEntryId id) noexcept
{
  return typed<ledger_api::EntryId>("journal entry id", id);
}

Result<ledger_api::TransferId> transferId(TransferId id) noexcept
{
  return typed<ledger_api::TransferId>("transfer id", id);
}

Result<AccountRow::CPtr> account(const AccountRecord& a) noexcept
{
  using R            = Result<AccountRow::CPtr>;
  const auto id      = accountId(a.id);
  const auto balance = typed<ledger_api::Cents>("balance", a.balance);
  const auto seq     = typed<ledger_api::Seq>("seq", a.seq);
  const auto owner   = typed<ledger_api::OwnerId>("owner", a.key.owner);
  const auto ref     = typed<ledger_api::AccountRef>("ref", a.key.ref);
  const auto money   = MoneyConfigValidator::create(a.key.unit.moneyType, a.key.unit.currency);
  if (!id.value || !balance.value || !seq.value || !owner.value || !ref.value || !money.model)
  {
    return R::fail("account " + std::to_string(a.id) + ": " + firstError(id, balance, seq, owner, ref) + money.error.value_or(""));
  }
  return built(AccountRowValidator::create(a.key.type,
                                           *owner.value,
                                           *ref.value,
                                           *id.value,
                                           *balance.value,
                                           *seq.value,
                                           a.open ? ledger_api::AccountStatus::Open : ledger_api::AccountStatus::Closed,
                                           money.model));
}

Result<NewEntry::CPtr> newEntry(const NewJournalEntry& e) noexcept
{
  using R      = Result<NewEntry::CPtr>;
  const auto f = entryFields(e);
  if (const auto error = f.error(); !error.empty())
  {
    return R::fail("journal entry: " + error);
  }
  if (!f.version.value || !f.service.value || !f.idempotencyKey.value || !f.reverses.value || !f.actor.value || !f.comment.value || !f.requestHash.value)
  {
    return R::fail("journal entry: a field is missing");
  }
  return built(NewEntryValidator::create(e.templ.id,
                                         *f.version.value,
                                         e.reason,
                                         *f.service.value,
                                         *f.idempotencyKey.value,
                                         *f.reverses.value,
                                         *f.actor.value,
                                         *f.comment.value,
                                         *f.requestHash.value,
                                         e.metadataJson));
}

Result<JournalEntryRow::CPtr> journalEntry(JournalEntryId id, const NewJournalEntry& e) noexcept
{
  using R      = Result<JournalEntryRow::CPtr>;
  const auto f = entryFields(e);
  const auto i = entryId(id);
  if (const auto error = f.error() + firstError(i); !error.empty())
  {
    return R::fail("journal entry " + std::to_string(id) + ": " + error);
  }
  if (!f.version.value || !f.service.value || !f.idempotencyKey.value || !f.reverses.value || !f.actor.value || !f.comment.value || !f.requestHash.value ||
      !i.value)
  {
    return R::fail("journal entry " + std::to_string(id) + ": a field is missing");
  }
  return built(JournalEntryRowValidator::create(e.templ.id,
                                                *f.version.value,
                                                e.reason,
                                                *f.service.value,
                                                *f.idempotencyKey.value,
                                                *f.reverses.value,
                                                *f.actor.value,
                                                *f.comment.value,
                                                *f.requestHash.value,
                                                e.metadataJson,
                                                *i.value));
}

Result<StoredEntry::CPtr> storedEntry(const JournalEntryRecord& e) noexcept
{
  using R      = Result<StoredEntry::CPtr>;
  const auto f = entryFields(e);
  const auto i = entryId(e.id);
  if (const auto error = f.error() + firstError(i); !error.empty())
  {
    return R::fail("journal entry " + std::to_string(e.id) + ": " + error);
  }
  if (!f.version.value || !f.service.value || !f.idempotencyKey.value || !f.reverses.value || !f.actor.value || !f.comment.value || !f.requestHash.value ||
      !i.value)
  {
    return R::fail("journal entry " + std::to_string(e.id) + ": a field is missing");
  }
  const auto links     = all<EntryLink>(e.links,
                                    [](const Link& l) noexcept
                                    {
                                      const auto ref = typed<ledger_api::LinkRef>("link ref", l.ref);
                                      if (!ref.value)
                                      {
                                        return Result<EntryLink>::fail(ref.error);
                                      }
                                      return valueOf(built(EntryLinkValidator::create(l.type, *ref.value)));
                                    });
  const auto transfers = all<TransferRow>(e.transfers,
                                          [](const TransferRecord& t) noexcept
                                          {
                                            return valueOf(transfer(t));
                                          });
  const auto postings  = all<PostingRow>(e.postings,
                                        [](const PostingRecord& p) noexcept
                                        {
                                          return valueOf(posting(p));
                                        });
  if (!links.value || !transfers.value || !postings.value)
  {
    return R::fail("journal entry " + std::to_string(e.id) + ": " + firstError(links, transfers, postings));
  }
  return built(StoredEntryValidator::create(e.templ.id,
                                            *f.version.value,
                                            e.reason,
                                            *f.service.value,
                                            *f.idempotencyKey.value,
                                            *f.reverses.value,
                                            *f.actor.value,
                                            *f.comment.value,
                                            *f.requestHash.value,
                                            e.metadataJson,
                                            *i.value,
                                            *links.value,
                                            *transfers.value,
                                            *postings.value));
}

Result<NewTransfer::CPtr> newTransfer(const TransferRecord& t) noexcept
{
  using R           = Result<NewTransfer::CPtr>;
  const auto entry  = entryId(t.entryId);
  const auto from   = accountId(t.fromId);
  const auto to     = accountId(t.toId);
  const auto amount = typed<ledger_api::PositiveCents>("amount", t.amount);
  const auto group  = typedIfAny<ledger_api::GroupRef>("group_ref", t.groupRef);
  if (!entry.value || !from.value || !to.value || !amount.value || !group.value)
  {
    return R::fail("transfer: " + firstError(entry, from, to, amount, group));
  }
  return built(NewTransferValidator::create(*entry.value, *from.value, *to.value, *amount.value, *group.value));
}

Result<TransferRow::CPtr> transfer(const TransferRecord& t) noexcept
{
  using R           = Result<TransferRow::CPtr>;
  const auto id     = transferId(t.id);
  const auto entry  = entryId(t.entryId);
  const auto from   = accountId(t.fromId);
  const auto to     = accountId(t.toId);
  const auto amount = typed<ledger_api::PositiveCents>("amount", t.amount);
  const auto group  = typedIfAny<ledger_api::GroupRef>("group_ref", t.groupRef);
  if (!id.value || !entry.value || !from.value || !to.value || !amount.value || !group.value)
  {
    return R::fail("transfer " + std::to_string(t.id) + ": " + firstError(id, entry, from, to, amount, group));
  }
  return built(TransferRowValidator::create(*entry.value, *from.value, *to.value, *amount.value, *group.value, *id.value));
}

Result<PostingRow::CPtr> posting(const PostingRecord& p) noexcept
{
  using R             = Result<PostingRow::CPtr>;
  const auto entry    = entryId(p.entryId);
  const auto transfer = transferId(p.transferId);
  const auto account  = accountId(p.accountId);
  const auto seq      = typed<ledger_api::Seq>("seq", p.seq);
  const auto amount   = typed<ledger_api::NonZeroCents>("amount", p.amount);
  const auto after    = typed<ledger_api::Cents>("balance_after", p.balanceAfter);
  if (!entry.value || !transfer.value || !account.value || !seq.value || !amount.value || !after.value)
  {
    return R::fail("posting " + std::to_string(p.accountId) + "/" + std::to_string(p.seq) + ": " + firstError(entry, transfer, account, seq, amount, after));
  }
  return built(PostingRowValidator::create(*entry.value, *transfer.value, *account.value, *seq.value, *amount.value, *after.value));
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
  const auto id       = accountId(account);
  const auto verified = typed<ledger_api::Seq>("verified_seq", seq);
  const auto held     = typed<ledger_api::Cents>("verified_balance", balance);
  if (!id.value || !verified.value || !held.value)
  {
    return Result<CheckpointRow::CPtr>::fail("checkpoint of " + std::to_string(account) + ": " + firstError(id, verified, held));
  }
  return built(CheckpointRowValidator::create(*id.value, *verified.value, *held.value));
}

NewJournalEntry raw(const NewEntry& e) noexcept
{
  return NewJournalEntry{
    .templ =
      TemplateRef{
        .id      = e.journal_template(),
        .version = e.template_version().value(),
      },
    .reason         = e.reason(),
    .service        = e.service().value(),
    .idempotencyKey = plain(e.idempotency_key()),
    .requestHash    = e.request_hash().value(),
    .metadataJson   = e.metadata(),
    .reverses       = plain(e.reverses()),
    .actor          = plain(e.actor()),
    .comment        = plain(e.comment()),
  };
}

TransferRecord raw(const NewTransfer& t) noexcept
{
  return TransferRecord{
    .id       = 0,
    .entryId  = t.journal_entry_id().value(),
    .fromId   = t.from_account_id().value(),
    .toId     = t.to_account_id().value(),
    .amount   = t.amount().value(),
    .groupRef = plain(t.group_ref()),
  };
}

PostingRecord raw(const PostingRow& p) noexcept
{
  return PostingRecord{
    .accountId    = p.account_id().value(),
    .transferId   = p.transfer_id().value(),
    .entryId      = p.journal_entry_id().value(),
    .seq          = p.seq().value(),
    .amount       = p.amount().value(),
    .balanceAfter = p.balance_after().value(),
  };
}

Unit unitOf(const MoneyConfig& m) noexcept
{
  return Unit{
    .moneyType = m.money_type(),
    .currency  = m.currency(),
  };
}

std::optional<AccountKey> key(const AccountRow& row) noexcept
{
  const auto money = row.money_config();
  if (!money)
  {
    return std::nullopt;
  }
  return AccountKey{
    .type  = row.type(),
    .owner = row.owner().value(),
    .unit  = unitOf(*money),
    .ref   = row.ref().value(),
  };
}

} // namespace ledger::rows
