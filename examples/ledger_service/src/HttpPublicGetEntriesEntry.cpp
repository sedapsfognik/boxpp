#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetEntriesEntry.hpp"
#include "src/Ledger.hpp"

#include <exception>
#include <map>
#include <vector>

using boxpp::HttpResult;

// GET /entries/{entry} on the `public` server: one journal entry as the ledger stored it — the
// template that posted it, why, and every transfer and posting, with readable account names.

// clang-format off
BOXPP_HTTP(LedgerService, EntryRef, query)
// clang-format on
{
  try
  {
    const auto entry = ledger_service::engine().entry(query->entry().value());
    if (!entry)
      return HttpResult<JournalEntry>(Pistache::Http::Code::Not_Found, "no journal entry " + std::to_string(query->entry().value()));

    std::map<ledger::AccountId, std::string> labels;
    auto label = [&](ledger::AccountId id) -> const std::string&
    {
      auto it = labels.find(id);
      if (it == labels.end())
      {
        const auto account = ledger_service::storage().account(id);
        it = labels.emplace(id, account ? ledger_service::accountLabel(account->key) : "account#" + std::to_string(id)).first;
      }
      return it->second;
    };

    std::vector<TransferLine> transfers;
    for (const auto& t : entry->transfers)
    {
      if (auto made = TransferLineValidator::create(label(t.fromId), label(t.toId), t.amount); made.model)
        transfers.push_back(*made.model);
    }
    std::vector<PostingLine> postings;
    for (const auto& p : entry->postings)
    {
      if (auto made = PostingLineValidator::create(label(p.accountId), p.seq, p.amount, p.balanceAfter); made.model)
        postings.push_back(*made.model);
    }
    const auto* templ = ledger_service::catalog().templ(entry->templ);
    return HttpResult<JournalEntry>(JournalEntryValidator::create(entry->id,
                                                                  templ ? templ->code : "template_" + std::to_string(entry->templ.id),
                                                                  entry->reason,
                                                                  entry->service,
                                                                  entry->idempotencyKey,
                                                                  entry->reverses,
                                                                  entry->actor,
                                                                  entry->comment,
                                                                  transfers,
                                                                  postings));
  }
  catch (const std::exception& e)
  {
    return HttpResult<JournalEntry>(Pistache::Http::Code::Service_Unavailable, std::string("the ledger's database failed: ") + e.what());
  }
}
