#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetEntriesEntry.hpp"
#include "src/Ledger.hpp"

#include "generated/cpp/enums/JournalTemplate.hpp"

#include <map>
#include <vector>

using boxpp::HttpResult;

// GET /entries/{entry} on the `public` server: one journal entry as the ledger stored it — the
// template that posted it, why, and every transfer and posting — accounts, templates and reasons
// as the protocol's enums.

// clang-format off
BOXPP_HTTP(LedgerService, EntryRef, query)
// clang-format on
{
  const auto entry = ledger_service::engine().entry(query->entry().value());
  if (!entry)
    return HttpResult<JournalEntry>(Pistache::Http::Code::Not_Found, "no journal entry " + std::to_string(query->entry().value()));

  // Transfers and postings name accounts by row id; the answer names them by what they are.
  std::map<ledger::AccountId, std::shared_ptr<Account>> accounts;
  auto accountOf = [&](ledger::AccountId id) -> const std::shared_ptr<Account>&
  {
    auto it = accounts.find(id);
    if (it == accounts.end())
    {
      const auto stored = ledger_service::storage().account(id);
      it = accounts.emplace(id, stored ? ledger_service::accountOf(stored->key) : nullptr).first;
    }
    return it->second;
  };

  std::vector<TransferLine> transfers;
  for (const auto& t : entry->transfers)
  {
    const auto& from = accountOf(t.fromId);
    const auto& to   = accountOf(t.toId);
    if (!from || !to)
      return HttpResult<JournalEntry>(Pistache::Http::Code::Internal_Server_Error, "an account of the entry has no protocol view");
    if (auto made = TransferLineValidator::create(t.amount, from, to); made.model)
      transfers.push_back(*made.model);
  }
  std::vector<PostingLine> postings;
  for (const auto& p : entry->postings)
  {
    const auto& account = accountOf(p.accountId);
    if (!account)
      return HttpResult<JournalEntry>(Pistache::Http::Code::Internal_Server_Error, "an account of the entry has no protocol view");
    if (auto made = PostingLineValidator::create(p.seq, p.amount, p.balanceAfter, account); made.model)
      postings.push_back(*made.model);
  }

  // The template and the reason are the protocol's enums (the chart generates the first; the
  // second is the platform's UpdateBalanceReason). A value outside them is a stale build.
  const auto templ  = ledger_api::fromInt<ledger_api::JournalTemplate>(static_cast<std::underlying_type_t<ledger_api::JournalTemplate>>(entry->templ.id));
  const auto reason = ledger_api::fromInt<ledger_api::UpdateBalanceReason>(static_cast<std::underlying_type_t<ledger_api::UpdateBalanceReason>>(entry->reason));
  if (!templ || !reason)
    return HttpResult<JournalEntry>(Pistache::Http::Code::Internal_Server_Error,
                                    "entry " + std::to_string(entry->id) + " has a template or reason the protocol doesn't know");
  return HttpResult<JournalEntry>(JournalEntryValidator::create(entry->id,
                                                                *templ,
                                                                entry->templ.version,
                                                                *reason,
                                                                entry->service,
                                                                entry->idempotencyKey,
                                                                entry->reverses,
                                                                entry->actor,
                                                                entry->comment,
                                                                transfers,
                                                                postings));
}
