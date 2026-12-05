#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalsReturned.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/payments.h"

// POST /withdrawals/returned on the `admin` server — cancelled or declined: pending → back to available.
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
      return ledger_service::engine().post(ledger::templates::payments::withdrawalReturn(ledger_service::meta(ledger_service::reason::Withdrawal), a));
    });
}
