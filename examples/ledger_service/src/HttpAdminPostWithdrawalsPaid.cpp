#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalsPaid.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/payments.h"

// POST /withdrawals/paid on the `admin` server — the provider paid it out: pending → the provider (fee_to_house stays with the house).
// Each step of a withdrawal is its own entry, keyed by the transaction and the step.

// clang-format off
BOXPP_HTTP(LedgerService, Withdrawal, body)
// clang-format on
{
  return ledger_service::answer(
    [&]
    {
      ledger::templates::payments::WithdrawalArgs a;
      a.player          = body->player().value();
      a.unit            = ledger_service::unitOf(body->currency());
      a.provider        = body->provider();
      a.amount          = body->amount().value();
      a.transactionUuid = body->transaction().value();
      a.feeToHouse      = body->fee_to_house().value_or(0);
      return ledger_service::engine().post(ledger::templates::payments::withdrawalPaid(ledger_service::meta(ledger_service::reason::Withdrawal), a));
    });
}
