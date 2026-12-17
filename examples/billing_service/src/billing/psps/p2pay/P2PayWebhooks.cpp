#include "billing/psps/p2pay/P2PayWebhooks.hpp"

#include "BillingService.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/psps/p2pay/P2PayStatuses.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/psps/P2PayDepositWebhookDataValidator.hpp"
#include "generated/cpp/models/psps/P2PayDepositWebhookValidator.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodDataValidator.hpp"

#include <string>

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::p2pay
{

namespace
{

std::optional<boxpp::ServiceError> balanceUpdated(BillingTx& tx,
                                                  const BillingSettings& settings,
                                                  const PaymentTransactionData& row,
                                                  billing_api::UpdateBalanceReason reason,
                                                  const std::optional<FundsOrZero>& delta) noexcept
{
  const boxpp::CreateResult<BalanceUpdated> event = BalanceUpdatedValidator::create({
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
boxpp::ServiceResult<PaymentTransactionData> recordWebhook(BillingTx& tx,
                                                           const BillingSettings& settings,
                                                           const PaymentTransactionData& previous,
                                                           billing_api::TransactionType type,
                                                           const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                           const billing_api::PspTxId& searchRequestId,
                                                           const std::string& body) noexcept
{
  NewPaymentTransactionData::Fields fields = payments::nextRowFields(previous, type);
  // TODO(billing): the money type is RealMoney whatever the payment's was (bug 7); kept. Today: P2PayPp.cpp:328.
  fields.money_type_id                                      = billing_api::MoneyType::RealMoney;
  fields.psp_id                                             = billing_api::PspId::P2Pay;
  fields.player_payment_method_id                           = method;
  fields.psp_transaction_id                                 = searchRequestId;
  fields.psp_response                                       = payments::payload(body);
  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::newRow(fields);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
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

boxpp::ServiceResult<boxpp::Uuid>
settle(BillingTx& tx, const BillingSettings& settings, const billing_api::PspTxId& searchRequestId, const std::string& status, const std::string& body) noexcept
{
  // TODO(billing): no filter on the provider or the payment's kind: any payment with this provider id
  // matches (bug 2); kept. Today: P2PayPp.cpp:300-314.
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> found = tx.latestRowByPspTxId(searchRequestId);
  if (!found.ok())
  {
    return boxpp::ServiceResult<boxpp::Uuid>::ofError(boxpp::errorOf(found));
  }

  if (!*found.value)
  {
    return boxpp::ServiceResult<boxpp::Uuid>::ofError(badRequest("failed to find transaction by uuid: " + searchRequestId.value()));
  }

  // TODO(billing): today the latest row with this provider id is the one read; here it is the payment's
  // latest row, locked (every later P2Pay row carries the id, so they are the same row).
  const boxpp::Uuid uuid                                                   = (*found.value)->uuid();
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(uuid);
  if (!latest.ok())
  {
    return boxpp::ServiceResult<boxpp::Uuid>::ofError(boxpp::errorOf(latest));
  }

  if (!*latest.value)
  {
    return boxpp::ServiceResult<boxpp::Uuid>::ofError(internal("no payment transaction " + uuid.value()));
  }

  const PaymentTransactionData& previous = **latest.value;
  // TODO(billing): the only duplicate guard is "the latest row isn't approved"; a repeated DONE answers
  // 400, which P2Pay may retry (bugs 5, 12); kept (the lock above is the one change: two concurrent DONEs no
  // longer both credit). Today: P2PayPp.cpp:321-324.
  if (previous.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return boxpp::ServiceResult<boxpp::Uuid>::ofError(badRequest("transaction is already finished"));
  }

  const billing_api::TransactionType type = depositRowType(status);
  if (type != billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    const boxpp::ServiceResult<PaymentTransactionData> recorded = recordWebhook(tx, settings, previous, type, std::nullopt, searchRequestId, body);
    if (!recorded.ok())
    {
      return boxpp::ServiceResult<boxpp::Uuid>::ofError(*recorded.error);
    }

    // In-flight statuses notify nobody (DepositAPI.cpp:1214-1219).
    if (type == billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider)
    {
      if (const std::optional<boxpp::ServiceError> notified =
            balanceUpdated(tx, settings, *recorded.value, billing_api::UpdateBalanceReason::DepositDeclineByPp, std::nullopt))
      {
        return boxpp::ServiceResult<boxpp::Uuid>::ofError(*notified);
      }
    }

    return boxpp::ServiceResult<boxpp::Uuid>::of(uuid);
  }

  const boxpp::CreateResult<NewPlayerPaymentMethodData> method = NewPlayerPaymentMethodDataValidator::create({
    .player_id       = previous.player_id(),
    .psp_id          = billing_api::PspId::P2Pay,
    .data            = payments::payload(""),
    .payment_account = std::nullopt,
  });

  if (!method.model)
  {
    return boxpp::ServiceResult<boxpp::Uuid>::ofError(internal("NewPlayerPaymentMethodData: " + method.error.value_or("")));
  }

  const boxpp::StorageResult<PlayerPaymentMethodData> saved = tx.savePaymentMethod(*method.model);
  if (!saved.ok())
  {
    return boxpp::ServiceResult<boxpp::Uuid>::ofError(boxpp::errorOf(saved));
  }

  const boxpp::ServiceResult<PaymentTransactionData> approved = recordWebhook(tx, settings, previous, type, saved.value->id(), searchRequestId, body);
  if (!approved.ok())
  {
    return boxpp::ServiceResult<boxpp::Uuid>::ofError(*approved.error);
  }

  const std::optional<billing_api::CentsOrZero> credited = payments::centsOrZero(approved.value->amount().value());
  if (!credited)
  {
    return boxpp::ServiceResult<boxpp::Uuid>::ofError(internal("a P2Pay deposit's amount is negative: " + std::to_string(approved.value->amount().value())));
  }

  const boxpp::CreateResult<FundsOrZero> funds = FundsOrZeroValidator::create({
    .money_type_id = approved.value->money_type_id(),
    .currency_id   = approved.value->currency_id(),
    .amount        = *credited,
  });

  if (!funds.model)
  {
    return boxpp::ServiceResult<boxpp::Uuid>::ofError(internal("FundsOrZero: " + funds.error.value_or("")));
  }

  if (const std::optional<boxpp::ServiceError> notified =
        balanceUpdated(tx, settings, *approved.value, billing_api::UpdateBalanceReason::DepositApproveByPp, *funds.model))
  {
    return boxpp::ServiceResult<boxpp::Uuid>::ofError(*notified);
  }

  return boxpp::ServiceResult<boxpp::Uuid>::of(uuid);
}

} // namespace

boxpp::ServiceResult<P2PayDepositWebhook> webhookOf(const std::string& body) noexcept
{
  // TODO(billing): today a body that isn't JSON answered {"error": "body is not a valid json: <body> -> …"}
  // from the route's validator, before P2Pay's code. Today: AccountAPI.cpp:515-528, 1144.
  if (nlohmann::json::parse(body, nullptr, false).is_discarded())
  {
    return boxpp::ServiceResult<P2PayDepositWebhook>::ofError(badRequest("body is not a valid json"));
  }

  const boxpp::CreateResult<P2PayDepositWebhook> webhook = modelOfJson<P2PayDepositWebhook, P2PayDepositWebhookValidator>(body);
  if (!webhook.model)
  {
    // TODO(billing): today a `data` or `signature` that isn't text (or a body that isn't an object) threw
    // nlohmann's type_error, a 500; kept as Internal. Today: P2PayPp.cpp:280-281.
    return boxpp::ServiceResult<P2PayDepositWebhook>::ofError(internal("failed to read the P2Pay webhook: " + webhook.error.value_or("")));
  }

  return boxpp::ServiceResult<P2PayDepositWebhook>::of(*webhook.model);
}

boxpp::ServiceResult<P2PayDepositWebhookData> signedDataOf(const P2PayDepositWebhook& webhook) noexcept
{
  const boxpp::CreateResult<P2PayDepositWebhookData> signedData =
    modelOfJson<P2PayDepositWebhookData, P2PayDepositWebhookDataValidator>(webhook.data().value_or(""));
  if (!signedData.model)
  {
    // TODO(billing): today `data` that isn't JSON threw from json::parse (a 500; the 400 meant for it was
    // dead code, bug 4); kept as Internal. Today: P2PayPp.cpp:288-292.
    return boxpp::ServiceResult<P2PayDepositWebhookData>::ofError(internal("failed to parse deposit webhook body: " + signedData.error.value_or("")));
  }

  return boxpp::ServiceResult<P2PayDepositWebhookData>::of(*signedData.model);
}

std::optional<boxpp::ServiceError>
recordDepositCallback(BillingService& billing, const billing_api::PspTxId& searchRequestId, const std::string& status, const std::string& requestBody) noexcept
{
  // What today's rows keep as the answer: the body as nlohmann wrote it back (P2PayPp.cpp:363, 429).
  const std::string body = nlohmann::json::parse(requestBody, nullptr, false).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
  const boxpp::ServiceResult<boxpp::Uuid> settled = billing.storage().write<boxpp::Uuid>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<boxpp::Uuid>
    {
      return settle(tx, billing.settings(), searchRequestId, status, body);
    });

  if (!settled.ok())
  {
    return settled.error;
  }

  return std::nullopt;
}

} // namespace billing::psps::p2pay
