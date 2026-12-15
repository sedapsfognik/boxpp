#include "billing/providers/p2pay/P2PayWebhooks.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/providers/p2pay/P2PaySignature.hpp"
#include "billing/providers/p2pay/P2PayStatuses.hpp"
#include "billing/storage/PaymentMethods.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/providers/P2PayDepositWebhookDataValidator.hpp"
#include "generated/cpp/models/providers/P2PayDepositWebhookValidator.hpp"
#include "generated/cpp/models/providers/P2PaySettings.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodDataValidator.hpp"

#include <string>

#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>

namespace billing::providers::p2pay
{

namespace
{

std::optional<BillingFailure> balanceUpdated(BillingTx& tx,
                                             const BillingSettings& settings,
                                             const PaymentTransactionData& row,
                                             billing_api::UpdateBalanceReason reason,
                                             const std::optional<FundsOrZero>& delta) noexcept
{
  const boxpp::CreateResult<BalanceUpdated> event = BalanceUpdatedValidator::create(BalanceUpdated::Fields{
    .player_id        = row.player_id(),
    .reason           = reason,
    .transaction_uuid = row.uuid(),
    .psp_id           = billing_api::PspId::P2Pay,
    .delta            = delta,
    .bonuses_updated  = reason == billing_api::UpdateBalanceReason::DepositApproveByPp,
  });
  if (!event.model)
  {
    return internal("BalanceUpdated: " + event.error.value_or(""));
  }
  return events::balanceUpdated(tx, settings, *event.model);
}

/// The webhook's row: `previous` with the new type and the same amount, fee and currency (the amount comes
/// from billing's rows, not from the webhook), P2Pay's id and the whole webhook body as the answer.
Outcome<PaymentTransactionData> recordWebhook(BillingTx& tx,
                                              const BillingSettings& settings,
                                              const PaymentTransactionData& previous,
                                              billing_api::TransactionType type,
                                              const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                              const billing_api::PspTxId& searchRequestId,
                                              const std::string& body) noexcept
{
  NewPaymentTransactionData::Fields fields = payments::nextRowFields(previous, type);
  // TODO(billing): the money type is RealMoney whatever the payment's was (bug 7); kept. Today: P2PayPp.cpp:328.
  fields.money_type_id                         = billing_api::MoneyType::RealMoney;
  fields.psp_id                                = billing_api::PspId::P2Pay;
  fields.player_payment_method_id              = method;
  fields.payment_provider_transaction_id       = searchRequestId;
  fields.payment_provider_response             = payments::payload(body);
  const Outcome<NewPaymentTransactionData> row = payments::newRow(fields);
  if (!row.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*row.failure);
  }
  if (type != billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return payments::record(tx, settings, *row.value);
  }
  // The stored amount already excludes the fee, so nothing is subtracted (P2PayPp.cpp:326-327).
  return payments::record(tx,
                          settings,
                          *row.value,
                          [](const PaymentTransactionData& stored)
                          {
                            return ledger::depositApproved(stored, stored.amount().value());
                          });
}

Outcome<boxpp::Uuid>
settle(BillingTx& tx, const BillingSettings& settings, const billing_api::PspTxId& searchRequestId, const std::string& status, const std::string& body) noexcept
{
  // TODO(billing): no filter on the provider or the payment's kind: any payment with this provider id
  // matches (bug 2); kept. Today: P2PayPp.cpp:300-314.
  const Outcome<std::optional<PaymentTransactionData>> found = storage::latestRowByPspTxId(tx, searchRequestId);
  if (!found.ok())
  {
    return Outcome<boxpp::Uuid>::fail(*found.failure);
  }
  if (!*found.value)
  {
    return Outcome<boxpp::Uuid>::fail(badRequest("failed to find transaction by uuid: " + searchRequestId.value()));
  }
  // TODO(billing): today the latest row with this provider id is the one read; here it is the payment's
  // latest row, locked (every later P2Pay row carries the id, so they are the same row).
  const boxpp::Uuid uuid                                      = (*found.value)->uuid();
  const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, uuid);
  if (!latest.ok())
  {
    return Outcome<boxpp::Uuid>::fail(*latest.failure);
  }
  if (!*latest.value)
  {
    return Outcome<boxpp::Uuid>::fail(internal("no payment transaction " + uuid.value()));
  }
  const PaymentTransactionData& previous = **latest.value;
  // TODO(billing): the only duplicate guard is "the latest row isn't approved"; a repeated DONE answers
  // 400, which P2Pay may retry (bugs 5, 12); kept (the lock above is the one change: two concurrent DONEs no
  // longer both credit). Today: P2PayPp.cpp:321-324.
  if (previous.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return Outcome<boxpp::Uuid>::fail(badRequest("transaction is already finished"));
  }

  const billing_api::TransactionType type = depositRowType(status);
  if (type != billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    const Outcome<PaymentTransactionData> recorded = recordWebhook(tx, settings, previous, type, std::nullopt, searchRequestId, body);
    if (!recorded.ok())
    {
      return Outcome<boxpp::Uuid>::fail(*recorded.failure);
    }
    // In-flight statuses notify nobody (DepositAPI.cpp:1214-1219).
    if (type == billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider)
    {
      if (const std::optional<BillingFailure> notified =
            balanceUpdated(tx, settings, *recorded.value, billing_api::UpdateBalanceReason::DepositDeclineByPp, std::nullopt))
      {
        return Outcome<boxpp::Uuid>::fail(*notified);
      }
    }
    return Outcome<boxpp::Uuid>::of(uuid);
  }

  const boxpp::CreateResult<NewPlayerPaymentMethodData> method = NewPlayerPaymentMethodDataValidator::create(NewPlayerPaymentMethodData::Fields{
    .player_id       = previous.player_id(),
    .psp_id          = billing_api::PspId::P2Pay,
    .data            = payments::payload(""),
    .payment_account = std::nullopt,
  });
  if (!method.model)
  {
    return Outcome<boxpp::Uuid>::fail(internal("NewPlayerPaymentMethodData: " + method.error.value_or("")));
  }
  const Outcome<PlayerPaymentMethodData> saved = storage::savePaymentMethod(tx, *method.model);
  if (!saved.ok())
  {
    return Outcome<boxpp::Uuid>::fail(*saved.failure);
  }
  const Outcome<PaymentTransactionData> approved = recordWebhook(tx, settings, previous, type, saved.value->id(), searchRequestId, body);
  if (!approved.ok())
  {
    return Outcome<boxpp::Uuid>::fail(*approved.failure);
  }
  const std::optional<billing_api::CentsOrZero> credited = payments::centsOrZero(approved.value->amount().value());
  if (!credited)
  {
    return Outcome<boxpp::Uuid>::fail(internal("a P2Pay deposit's amount is negative: " + std::to_string(approved.value->amount().value())));
  }
  const boxpp::CreateResult<FundsOrZero> funds = FundsOrZeroValidator::create(FundsOrZero::Fields{
    .money_type_id = approved.value->money_type_id(),
    .currency_id   = approved.value->currency_id(),
    .amount        = *credited,
  });
  if (!funds.model)
  {
    return Outcome<boxpp::Uuid>::fail(internal("FundsOrZero: " + funds.error.value_or("")));
  }
  if (const std::optional<BillingFailure> notified =
        balanceUpdated(tx, settings, *approved.value, billing_api::UpdateBalanceReason::DepositApproveByPp, *funds.model))
  {
    return Outcome<boxpp::Uuid>::fail(*notified);
  }
  return Outcome<boxpp::Uuid>::of(uuid);
}

} // namespace

std::optional<BillingFailure> depositWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept
{
  const std::optional<P2PaySettings>& settings = billing.settings().providers().p2pay();
  if (!settings)
  {
    return internal("P2Pay is not configured");
  }
  // TODO(billing): today a body that isn't JSON answered {"error": "body is not a valid json: <body> -> …"}
  // from the route's validator, before P2Pay's code. Today: AccountAPI.cpp:515-528, 1144.
  const nlohmann::json parsed = nlohmann::json::parse(request.body(), nullptr, false);
  if (parsed.is_discarded())
  {
    return badRequest("body is not a valid json");
  }
  // What today's rows keep as the answer: the body as nlohmann wrote it back (P2PayPp.cpp:363, 429).
  const std::string body                                 = parsed.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
  const boxpp::CreateResult<P2PayDepositWebhook> webhook = modelOfJson<P2PayDepositWebhook, P2PayDepositWebhookValidator>(request.body());
  if (!webhook.model)
  {
    // TODO(billing): today a `data` or `signature` that isn't text (or a body that isn't an object) threw
    // nlohmann's type_error, a 500; kept as Internal. Today: P2PayPp.cpp:280-281.
    return internal("failed to read the P2Pay webhook: " + webhook.error.value_or(""));
  }
  const std::string data = webhook.model->data().value_or("");
  // TODO(billing): review — changed from today: the check was inverted, so any unsigned webhook credited
  // its deposit (bug 1); here a webhook must carry P2Pay's signature. Today: P2PayPp.cpp:283-286.
  if (!signedByP2Pay(data, webhook.model->signature().value_or(""), settings->public_key()))
  {
    return badRequest("failed signature check");
  }
  const boxpp::CreateResult<P2PayDepositWebhookData> signedData = modelOfJson<P2PayDepositWebhookData, P2PayDepositWebhookDataValidator>(data);
  if (!signedData.model)
  {
    // TODO(billing): today `data` that isn't JSON threw from json::parse (a 500; the 400 meant for it was
    // dead code, bug 4); kept as Internal. Today: P2PayPp.cpp:288-292.
    return internal("failed to parse deposit webhook body: " + signedData.error.value_or(""));
  }
  const std::string searchRequestId                    = signedData.model->searchRequestId().value_or("");
  const std::optional<billing_api::PspTxId> providerId = payments::pspTxId(searchRequestId);
  if (!providerId)
  {
    return badRequest("failed to find transaction by uuid: " + searchRequestId);
  }
  const std::string status           = signedData.model->status().value_or("");
  const Outcome<boxpp::Uuid> settled = billing.storage().write<boxpp::Uuid>(
    [&](BillingTx& tx) -> Outcome<boxpp::Uuid>
    {
      return settle(tx, billing.settings(), *providerId, status, body);
    });
  if (!settled.ok())
  {
    return settled.failure;
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), *settled.value);
  return std::nullopt;
}

} // namespace billing::providers::p2pay
