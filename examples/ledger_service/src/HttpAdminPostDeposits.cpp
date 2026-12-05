#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDeposits.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/payments.h"

// POST /deposits on the `admin` server: the provider approved a deposit. The body is a validated
// Deposit (a positive amount, a known currency, a UUID transaction). The template moves the money
// from the provider's clearing account to the player — repaying any debt first — and the
// transaction plus state are the idempotency key, so a repeated webhook is already_posted.

// clang-format off
BOXPP_HTTP(LedgerService, Deposit, body)
// clang-format on
{
  return ledger_service::answer(
    [&]
    {
      ledger::templates::payments::DepositArgs a;
      a.player          = body->player().value();
      a.unit            = ledger_service::unitOf(body->currency());
      a.provider        = body->provider();
      a.amount          = body->amount().value();
      a.transactionUuid = body->transaction().value();
      return ledger_service::engine().post(ledger::templates::payments::depositApprove(ledger_service::meta(ledger_service::reason::Deposit), a));
    });
}
