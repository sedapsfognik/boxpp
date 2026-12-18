#include "psps/gumballpay/GumBallPayPoller.hpp"

#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/GumBallPayAnswerTypeConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/psps/GumBallPayStatusAnswerValidator.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodDataValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/money/Amounts.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/gumballpay/GumBallPayCards.hpp"
#include "psps/gumballpay/GumBallPayOrders.hpp"
#include "psps/gumballpay/GumBallPayPaynet.hpp"
#include "psps/gumballpay/GumBallPayRows.hpp"
#include "psps/gumballpay/GumBallPayStatusMap.hpp"
#include "psps/transport/FormModel.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/EnumConversions.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace billing::psps::gumballpay
{

namespace
{

// A field of Paynet's answer as it sent it, "" when absent (today's value(key, "")).
std::string getField(const std::map<std::string, std::string>& answer, const std::string& key) noexcept
{
  const std::string* const value = boxpp::valueAt(answer, key);
  return value != nullptr ? *value : std::string();
}

// Expires a link older than the window (GumBallPayPp.cpp:385-414): DepositLinkExpired with the link's amount
// and Paynet's order id; no balance effect, no notification.
std::optional<boxpp::ServiceError> expireLink(BillingService& billing, const PaymentTransactionData& link) noexcept
{
  return billing.getStorage().writeStatus(
    [&](BillingTx& tx) -> std::optional<boxpp::ServiceError>
    {
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(link.uuid());
      if (!latestRowLocked.ok())
      {
        return boxpp::asServiceError(boxpp::errorOf(latestRowLocked));
      }

      // TODO(billing): review — changed from today: the payment is locked and its latest row read again, so a
      // row written since the round started wins (today no lock: two instances could act twice, bug #17).
      if (!*latestRowLocked.value || (*latestRowLocked.value)->id() != link.id())
      {
        return std::nullopt;
      }

      const std::optional<billing_api::CentsOrZero> noFee = payments::getCentsOrZero(0);
      if (!noFee)
      {
        return internal("GumBallPay: 0 is not CentsOrZero");
      }

      // The row being built: the link's fields, its provider id kept.
      NewPaymentTransactionData::Fields fields                  = payments::getNextRowFields(link, billing_api::TransactionType::DepositLinkExpired);
      fields.fee                                                = *noFee;
      fields.psp_transaction_id                                 = link.psp_transaction_id();
      const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::getNewRow(fields);
      if (!row.ok())
      {
        return row.error;
      }

      return payments::record(tx, billing.getSettings(), *row.value).error;
    });
}

// The payment method of an approved order: the payer's e-mail as {"account": …} (GumBallPayPp.cpp:626-664).
boxpp::ServiceResult<std::optional<billing_api::PlayerPaymentMethodId>>
getPaymentMethodOf(BillingTx& tx, const PaymentTransactionData& previous, bool approved, const std::string& email) noexcept
{
  if (!approved)
  {
    return boxpp::ServiceResult<std::optional<billing_api::PlayerPaymentMethodId>>::of(std::nullopt);
  }

  const nlohmann::json data{{"account", email}};

  // TODO(billing): today a failure to save the method is swallowed and the row is written without one; here it
  // fails the order.
  const boxpp::StorageResult<PlayerPaymentMethodData> saved =
    tx.savePaymentMethodByData(expectValid(NewPlayerPaymentMethodDataValidator::create({
                                             .player_id       = previous.player_id(),
                                             .psp_id          = billing_api::PspId::GumBallPay,
                                             .data            = payments::getPayload(data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)),
                                             .payment_account = std::nullopt,
                                           }),
                                           "NewPlayerPaymentMethodData"));

  if (!saved.ok())
  {
    return boxpp::ServiceResult<std::optional<billing_api::PlayerPaymentMethodId>>::ofError(boxpp::errorOf(saved));
  }

  return boxpp::ServiceResult<std::optional<billing_api::PlayerPaymentMethodId>>::of(saved.value->id());
}

// What the player's apps are told (GumBallPayPp.cpp:709-720, 750-760): an approval with the credited amount
// and the bonuses, a decline without.
std::optional<boxpp::ServiceError> notifyPlayer(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row) noexcept
{
  if (row.type_id() != billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return events::balanceUpdated(tx,
                                  settings,
                                  expectValid(BalanceUpdatedValidator::create({
                                                .player_id        = row.player_id(),
                                                .reason           = billing_api::UpdateBalanceReason::DepositDeclineByPp,
                                                .transaction_uuid = row.uuid(),
                                                .psp_id           = billing_api::PspId::GumBallPay,
                                                .bonuses_updated  = false,
                                              }),
                                              "BalanceUpdated"));
  }

  const std::optional<billing_api::CentsOrZero> credited = payments::getCentsOrZero(row.amount().value());
  if (!credited)
  {
    return internal("GumBallPay: an approved amount is negative: " + std::to_string(row.amount().value()));
  }

  const FundsOrZero delta = expectValid(FundsOrZeroValidator::create({
                                          .money_type_id = row.money_type_id(),
                                          .currency_id   = row.currency_id(),
                                          .amount        = *credited,
                                        }),
                                        "FundsOrZero");

  return events::balanceUpdated(tx,
                                settings,
                                expectValid(BalanceUpdatedValidator::create({
                                              .player_id        = row.player_id(),
                                              .reason           = billing_api::UpdateBalanceReason::DepositApproveByPp,
                                              .transaction_uuid = row.uuid(),
                                              .psp_id           = billing_api::PspId::GumBallPay,
                                              .delta            = delta,
                                              .bonuses_updated  = true,
                                            }),
                                            "BalanceUpdated"));
}

// Today only logs an approved card KYC doesn't know (GumBallPayPp.cpp:694-707). The mask is no PAN.
void logUnknownCard(BillingTx& tx, const PaymentTransactionData& row, const GumBallPayStatusAnswer& status) noexcept
{
  const std::string mask                 = status.bin().value_or("") + "+" + status.last_four_digits().value_or("");
  const boxpp::ServiceResult<bool> known = hasKycCard(tx, row.player_id(), mask);
  if (known.ok() && !*known.value)
  {
    spdlog::error("[billing] GumBallPay: no KYC card {} for player {}", mask, row.player_id().value());
  }
}

// One order's status, in the payment's transaction: the conversion failure's row, or the status's.
std::optional<boxpp::ServiceError> appendStatus(BillingService& billing,
                                                BillingTx& tx,
                                                const boxpp::Uuid& transactionUuid,
                                                const GumBallPayStatusAnswer& status,
                                                billing_api::Currency currency,
                                                std::int64_t cents,
                                                const boxpp::ServiceResult<std::int64_t>& converted,
                                                const std::string& response) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(transactionUuid);
  if (!latestRowLocked.ok())
  {
    return boxpp::asServiceError(boxpp::errorOf(latestRowLocked));
  }

  if (!*latestRowLocked.value)
  {
    // Today InternalErrorException{2, …}: the round stops.
    return internal("failed to find transaction id: " + transactionUuid.value());
  }

  const PaymentTransactionData& previous = **latestRowLocked.value;
  // TODO(billing): review — changed from today: the payment is locked and must still be at its link, so a row
  // written since the round started wins (today no lock, bug #17).
  if (previous.type_id() != billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider)
  {
    return std::nullopt;
  }

  const std::string paynetOrderId = status.paynet_order_id().value_or("");
  if (!converted.ok())
  {
    // Today the conversion failure is written whatever the order's status, and the round goes on.
    return recordConversionFailure(tx,
                                   billing.getSettings(),
                                   previous,
                                   billing_api::MoneyType::RealMoney,
                                   currency,
                                   cents,
                                   std::nullopt,
                                   response,
                                   std::optional<std::string>(paynetOrderId))
      .error;
  }

  const std::optional<billing_api::TransactionType> transactionType = getTransactionType(status.status().value_or(""));
  if (!transactionType)
  {
    return std::nullopt;
  }

  const bool approved                                 = *transactionType == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
  const std::optional<billing_api::Cents> amount      = payments::getCents(*converted.value);
  const std::optional<billing_api::CentsOrZero> noFee = payments::getCentsOrZero(0);

  const boxpp::ServiceResult<std::optional<billing_api::PlayerPaymentMethodId>> paymentMethodOf =
    getPaymentMethodOf(tx, previous, approved, status.email().value_or(""));

  if (!amount || !noFee)
  {
    return internal("GumBallPay: a converted amount breaks its type: " + std::to_string(*converted.value));
  }

  if (!paymentMethodOf.ok())
  {
    return paymentMethodOf.error;
  }

  // The row being built: the link's fields with the order's. The credit is Paynet's amount and currency,
  // converted to the base currency (unlike MonoFop).
  NewPaymentTransactionData::Fields fields                   = payments::getNextRowFields(previous, *transactionType);
  fields.money_type_id                                       = billing_api::MoneyType::RealMoney;
  fields.currency_id                                         = billing.getExchange().getBaseCurrency();
  fields.amount                                              = *amount;
  fields.fee                                                 = *noFee;
  fields.player_payment_method_id                            = *paymentMethodOf.value;
  fields.psp_transaction_id                                  = payments::getPspTxId(paynetOrderId);
  fields.psp_response                                        = payments::getPayload(response);
  const boxpp::ServiceResult<NewPaymentTransactionData> next = payments::getNewRow(fields);
  if (!next.ok())
  {
    return next.error;
  }

  const boxpp::ServiceResult<PaymentTransactionData> recorded = approved ? payments::record(tx,
                                                                                            billing.getSettings(),
                                                                                            *next.value,
                                                                                            [](const PaymentTransactionData& row)
                                                                                            {
                                                                                              return ledger::depositApproved(row, row.amount().value());
                                                                                            })
                                                                         : payments::record(tx, billing.getSettings(), *next.value);

  if (!recorded.ok())
  {
    return recorded.error;
  }

  if (approved)
  {
    logUnknownCard(tx, *recorded.value, status);
  }

  return notifyPlayer(tx, billing.getSettings(), *recorded.value);
}

// A status-response: today's branches of the poller's loop (GumBallPayPp.cpp:550-763).
std::optional<boxpp::ServiceError> applyStatus(BillingService& billing, const std::map<std::string, std::string>& answer) noexcept
{
  const boxpp::CreateResult<GumBallPayStatusAnswer> formModel = getFormModel<GumBallPayStatusAnswer, GumBallPayStatusAnswerValidator>(getModelKeys(answer));
  if (!formModel.model)
  {
    return internal("GumBallPay status answer: " + formModel.error.value_or("not an answer"));
  }

  const std::string currencyText                      = formModel.model->currency().value_or("");
  const std::optional<billing_api::Currency> currency = boxpp::fromString<billing_api::Currency>(currencyText);
  // TODO(billing): today an unknown currency became Currency::Invalid, whose conversion failed and wrote a
  // conversion-failure row in it; a row can't hold it here, so the round stops instead.
  if (!currency)
  {
    return internal("GumBallPay: unknown currency '" + currencyText + "'");
  }

  // TODO(billing): (money_t)(double(amount) * 100) truncates: "10.29" credits 1028 (bug #13); kept. Today a
  // non-number threw (bad_lexical_cast) and stopped the round; here too.
  const std::optional<std::int64_t> cents = money::getCentsTruncated(formModel.model->amount().value_or(""));
  if (!cents)
  {
    return internal("GumBallPay: the amount is not a number: " + formModel.model->amount().value_or(""));
  }

  const std::string merchantOrderId           = formModel.model->merchant_order_id().value_or("");
  const std::optional<boxpp::Uuid> parsedUuid = boxpp::Uuid::create(merchantOrderId).value;
  if (!parsedUuid)
  {
    return internal("failed to find transaction id: " + merchantOrderId);
  }

  const boxpp::Uuid transactionUuid                  = *parsedUuid;
  const boxpp::ServiceResult<std::int64_t> converted = billing.getExchange().toBase(*cents, *currency);
  const std::string response                         = answerJson(answer);
  const GumBallPayStatusAnswer& statusAnswer         = *formModel.model;

  const std::optional<boxpp::ServiceError> failed = billing.getStorage().writeStatus(
    [&](BillingTx& tx)
    {
      return appendStatus(billing, tx, transactionUuid, statusAnswer, *currency, *cents, converted, response);
    });

  if (failed)
  {
    return failed;
  }

  return std::nullopt;
}

} // namespace

std::optional<boxpp::ServiceError> checkPendingDeposits(BillingService& billing) noexcept
{
  const std::optional<GumBallPaySettings>& settings = billing.getSettings().psps().gumballpay();
  if (!settings)
  {
    return internal("GumBallPay is not configured");
  }

  // TODO(billing): every payment whose latest row is a link is read, all providers, and GumBallPay's kept, with
  // no limit (bug #16: deposit_refresh_thread.transactions_count is never read); kept. Today's query took the
  // uuids whose highest type id is 3, so after the poller's own conversion-failure row (8) a deposit is never
  // polled again (bug #11); the latest row's type does the same.
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> pending =
    billing.getStorage().getLatestRowsWithTypes({billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider});

  if (!pending.ok())
  {
    return boxpp::asServiceError(boxpp::errorOf(pending));
  }

  const std::chrono::system_clock::time_point expiredBefore =
    std::chrono::system_clock::now() - std::chrono::milliseconds(settings->time_allowed_to_use_deposit_link_ms());

  // The links still in their window, asked about after every expired one is written (as today).
  std::vector<PaymentTransactionData> polled;
  for (const PaymentTransactionData& link : *pending.value)
  {
    if (link.psp_id() != billing_api::PspId::GumBallPay)
    {
      continue;
    }

    if (link.created_at() < expiredBefore)
    {
      spdlog::info("[billing] GumBallPay: expiring the deposit link of player {}, uuid {}", link.player_id().value(), link.uuid().value());
      if (const std::optional<boxpp::ServiceError> failed = expireLink(billing, link))
      {
        return failed;
      }

      continue;
    }

    polled.push_back(link);
  }

  for (const PaymentTransactionData& link : polled)
  {
    const std::string orderId = link.psp_transaction_id() ? std::string(link.psp_transaction_id()->value()) : std::string();
    const boxpp::ServiceResult<std::map<std::string, std::string>> orderStatus = getOrderStatus(billing, *settings, link.uuid(), orderId);
    if (!orderStatus.ok())
    {
      return orderStatus.error;
    }

    if (getField(*orderStatus.value, "type") != billing_api::toStringStd(billing_api::GumBallPayAnswerType::StatusResponse))
    {
      // TODO(billing): the error is read as error_code / error_message while Paynet sends error-code /
      // error-message, so both are always empty (bug #15); kept. Today: GumBallPayPp.cpp:765-771.
      return internal(billing_api::DepositErrorCode::DepositPreparationFailed,
                      link.uuid().value() + ", error code: " + getField(*orderStatus.value, "error_code") +
                        ", error message: " + getField(*orderStatus.value, "error_message"));
    }

    if (const std::optional<boxpp::ServiceError> failed = applyStatus(billing, *orderStatus.value))
    {
      return failed;
    }
  }

  return std::nullopt;
}

} // namespace billing::psps::gumballpay
