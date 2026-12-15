#include "generated/cpp/service/BillingService/endpoints/ChronLedgerOutbox.hpp"

#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/withdrawals/RefusedHold.hpp"
#include "src/glue/BillingLifetime.hpp"

#include <boxpp/service/chron/ChronResult.hpp>
#include <spdlog/spdlog.h>

// chron/ledger_outbox (every 5 s): posts what the ledger is still owed, 100 rows a run. A handler posts
// its own rows right after it commits; this is for the ones the ledger didn't answer then.

BOXPP_CHRON(BillingService)
{
  billing::Billing& billing       = billing_service::app();
  const BillingSettings& settings = billing.settings();
  const billing::Outcome<std::uint32_t> run =
    billing::ledger::deliverPending(billing.storage(),
                                    billing.ledger(),
                                    100,
                                    [&settings](billing::BillingTx& tx, const LedgerPostingData& posting, const PostingAnswer& answer)
                                    {
                                      return billing::withdrawals::closeRefusedHold(tx, settings, posting, answer);
                                    });
  if (!run.ok())
  {
    return boxpp::ChronResult::error(run.failure->description());
  }
  if (*run.value > 0)
  {
    spdlog::info("[billing] ledger outbox: {} posting(s) delivered", *run.value);
  }
  return boxpp::ChronResult::ok();
}
