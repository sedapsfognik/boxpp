#include "billing/providers/gumballpay/GumBallPayPoller.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/money/Amounts.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/providers/gumballpay/GumBallPayCards.hpp"
#include "billing/providers/gumballpay/GumBallPayOrders.hpp"
#include "billing/providers/gumballpay/GumBallPayPaynet.hpp"
#include "billing/providers/gumballpay/GumBallPayRows.hpp"
#include "billing/providers/gumballpay/GumBallPayStatusMap.hpp"
#include "billing/storage/PaymentMethods.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "billing/transport/FormModel.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/GumBallPayAnswerTypeConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/providers/GumBallPayStatusAnswerValidator.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodDataValidator.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/EnumConversions.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace billing::providers::gumballpay
{

namespace
{

// A field of Paynet's answer as it sent it, "" when absent (today's value(key, "")).
std::string fieldOf(const std::map<std::string, std::string>& answer, const std::string& key) noexcept
{
  const std::string* const value = boxpp::valueAt(answer, key);
  return value != nullptr ? *value : std::string();
}

// Expires a link older than the window (GumBallPayPp.cpp:385-414): DepositLinkExpired with the link's amount
// and Paynet's order id; no balance effect, no notification.
std::optional<BillingFailure> expireLink(Billing& billing, const PaymentTransactionData& link) noexcept
{
  return billing.storage().writeStatus(
    [&](BillingTx& tx) -> std::optional<BillingFailure>
    {
      const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, link.uuid());
      if (!latest.ok())
      {
        return latest.failure;
      }
      // TODO(billing): review — changed from today: the payment is locked and its latest row read again, so a
      // row written since the round started wins (today no lock: two instances could act twice, bug #17).
      if (!*latest.value || (*latest.value)->id() != link.id())
      {
        return std::nullopt;
      }
      const std::optional<billing_api::CentsOrZero> noFee = payments::centsOrZero(0);
      if (!noFee)
      {
        return internal("GumBallPay: 0 is not CentsOrZero");
      }
      // The row being built: the link's fields, its provider id kept.
      NewPaymentTransactionData::Fields fields     = payments::nextRowFields(link, billing_api::TransactionType::DepositLinkExpired);
      fields.fee                                   = *noFee;
      fields.payment_provider_transaction_id       = link.payment_provider_transaction_id();
      const Outcome<NewPaymentTransactionData> row = payments::newRow(fields);
      if (!row.ok())
      {
        return row.failure;
      }
      return payments::record(tx, billing.settings(), *row.value).failure;
    });
}

// The payment method of an approved order: the payer's e-mail as {"account": …} (GumBallPayPp.cpp:626-664).
Outcome<std::optional<billing_api::PlayerPaymentMethodId>>
paymentMethodOf(BillingTx& tx, const PaymentTransactionData& previous, bool approved, const std::string& email) noexcept
{
  if (!approved)
  {
    return Outcome<std::optional<billing_api::PlayerPaymentMethodId>>::of(std::nullopt);
  }
  const nlohmann::json data{{"account", email}};
  // TODO(billing): today a failure to save the method is swallowed and the row is written without one; here it
  // fails the order.
  const Outcome<PlayerPaymentMethodData> saved =
    storage::savePaymentMethodByData(tx,
                                     expectValid(NewPlayerPaymentMethodDataValidator::create(NewPlayerPaymentMethodData::Fields{
                                                   .player_id       = previous.player_id(),
                                                   .psp_id          = billing_api::PspId::GumBallPay,
                                                   .data            = payments::payload(data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)),
                                                   .payment_account = std::nullopt,
                                                 }),
                                                 "NewPlayerPaymentMethodData"));
  if (!saved.ok())
  {
    return Outcome<std::optional<billing_api::PlayerPaymentMethodId>>::fail(*saved.failure);
  }
  return Outcome<std::optional<billing_api::PlayerPaymentMethodId>>::of(saved.value->id());
}

// What the player's apps are told (GumBallPayPp.cpp:709-720, 750-760): an approval with the credited amount
// and the bonuses, a decline without.
std::optional<BillingFailure> notifyPlayer(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row) noexcept
{
  if (row.type_id() != billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return events::balanceUpdated(tx,
                                  settings,
                                  expectValid(BalanceUpdatedValidator::create(BalanceUpdated::Fields{
                                                .player_id        = row.player_id(),
                                                .reason           = billing_api::UpdateBalanceReason::DepositDeclineByPp,
                                                .transaction_uuid = row.uuid(),
                                                .psp_id           = billing_api::PspId::GumBallPay,
                                                .bonuses_updated  = false,
                                              }),
                                              "BalanceUpdated"));
  }
  const std::optional<billing_api::CentsOrZero> credited = payments::centsOrZero(row.amount().value());
  if (!credited)
  {
    return internal("GumBallPay: an approved amount is negative: " + std::to_string(row.amount().value()));
  }
  const FundsOrZero delta = expectValid(FundsOrZeroValidator::create(FundsOrZero::Fields{
                                          .money_type_id = row.money_type_id(),
                                          .currency_id   = row.currency_id(),
                                          .amount        = *credited,
                                        }),
                                        "FundsOrZero");
  return events::balanceUpdated(tx,
                                settings,
                                expectValid(BalanceUpdatedValidator::create(BalanceUpdated::Fields{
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
  const std::string mask    = status.bin().value_or("") + "+" + status.last_four_digits().value_or("");
  const Outcome<bool> known = hasKycCard(tx, row.player_id(), mask);
  if (known.ok() && !*known.value)
  {
    spdlog::error("[billing] GumBallPay: no KYC card {} for player {}", mask, row.player_id().value());
  }
}

// One order's status, in the payment's transaction: the conversion failure's row, or the status's.
std::optional<BillingFailure> appendStatus(Billing& billing,
                                           BillingTx& tx,
                                           const boxpp::Uuid& transactionUuid,
                                           const GumBallPayStatusAnswer& status,
                                           billing_api::Currency currency,
                                           std::int64_t cents,
                                           const Outcome<std::int64_t>& converted,
                                           const std::string& response) noexcept
{
  const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, transactionUuid);
  if (!latest.ok())
  {
    return latest.failure;
  }
  if (!*latest.value)
  {
    // Today InternalErrorException{2, …}: the round stops.
    return internal("failed to find transaction id: " + transactionUuid.value());
  }
  const PaymentTransactionData& previous = **latest.value;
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
                                   billing.settings(),
                                   previous,
                                   billing_api::MoneyType::RealMoney,
                                   currency,
                                   cents,
                                   std::nullopt,
                                   response,
                                   std::optional<std::string>(paynetOrderId))
      .failure;
  }
  const std::optional<billing_api::TransactionType> newType = transactionTypeOf(status.status().value_or(""));
  if (!newType)
  {
    return std::nullopt;
  }
  const bool approved                                                     = *newType == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
  const std::optional<billing_api::Cents> amount                          = payments::cents(*converted.value);
  const std::optional<billing_api::CentsOrZero> noFee                     = payments::centsOrZero(0);
  const Outcome<std::optional<billing_api::PlayerPaymentMethodId>> method = paymentMethodOf(tx, previous, approved, status.email().value_or(""));
  if (!amount || !noFee)
  {
    return internal("GumBallPay: a converted amount breaks its type: " + std::to_string(*converted.value));
  }
  if (!method.ok())
  {
    return method.failure;
  }
  // The row being built: the link's fields with the order's. The credit is Paynet's amount and currency,
  // converted to the base currency (unlike MonoFop).
  NewPaymentTransactionData::Fields fields      = payments::nextRowFields(previous, *newType);
  fields.money_type_id                          = billing_api::MoneyType::RealMoney;
  fields.currency_id                            = billing.exchange().baseCurrency();
  fields.amount                                 = *amount;
  fields.fee                                    = *noFee;
  fields.player_payment_method_id               = *method.value;
  fields.payment_provider_transaction_id        = payments::pspTxId(paynetOrderId);
  fields.payment_provider_response              = payments::payload(response);
  const Outcome<NewPaymentTransactionData> next = payments::newRow(fields);
  if (!next.ok())
  {
    return next.failure;
  }
  const Outcome<PaymentTransactionData> recorded = approved ? payments::record(tx,
                                                                               billing.settings(),
                                                                               *next.value,
                                                                               [](const PaymentTransactionData& row)
                                                                               {
                                                                                 return ledger::depositApproved(row, row.amount().value());
                                                                               })
                                                            : payments::record(tx, billing.settings(), *next.value);
  if (!recorded.ok())
  {
    return recorded.failure;
  }
  if (approved)
  {
    logUnknownCard(tx, *recorded.value, status);
  }
  return notifyPlayer(tx, billing.settings(), *recorded.value);
}

// A status-response: today's branches of the poller's loop (GumBallPayPp.cpp:550-763).
std::optional<BillingFailure> applyStatus(Billing& billing, const std::map<std::string, std::string>& answer) noexcept
{
  const boxpp::CreateResult<GumBallPayStatusAnswer> status = formModel<GumBallPayStatusAnswer, GumBallPayStatusAnswerValidator>(modelKeys(answer));
  if (!status.model)
  {
    return internal("GumBallPay status answer: " + status.error.value_or("not an answer"));
  }
  const std::string currencyText                      = status.model->currency().value_or("");
  const std::optional<billing_api::Currency> currency = boxpp::fromString<billing_api::Currency>(currencyText);
  // TODO(billing): today an unknown currency became Currency::Invalid, whose conversion failed and wrote a
  // conversion-failure row in it; a row can't hold it here, so the round stops instead.
  if (!currency)
  {
    return internal("GumBallPay: unknown currency '" + currencyText + "'");
  }
  // TODO(billing): (money_t)(double(amount) * 100) truncates: "10.29" credits 1028 (bug #13); kept. Today a
  // non-number threw (bad_lexical_cast) and stopped the round; here too.
  const std::optional<std::int64_t> cents = money::centsTruncated(status.model->amount().value_or(""));
  if (!cents)
  {
    return internal("GumBallPay: the amount is not a number: " + status.model->amount().value_or(""));
  }
  const std::string merchantOrderId           = status.model->merchant_order_id().value_or("");
  const std::optional<boxpp::Uuid> parsedUuid = boxpp::Uuid::create(merchantOrderId).value;
  if (!parsedUuid)
  {
    return internal("failed to find transaction id: " + merchantOrderId);
  }
  const boxpp::Uuid transactionUuid          = *parsedUuid;
  const Outcome<std::int64_t> converted      = billing.exchange().toBase(*cents, *currency);
  const std::string response                 = answerJson(answer);
  const GumBallPayStatusAnswer& statusAnswer = *status.model;
  const std::optional<BillingFailure> failed = billing.storage().writeStatus(
    [&](BillingTx& tx)
    {
      return appendStatus(billing, tx, transactionUuid, statusAnswer, *currency, *cents, converted, response);
    });
  if (failed)
  {
    return failed;
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), transactionUuid);
  return std::nullopt;
}

} // namespace

std::optional<BillingFailure> checkPendingDeposits(Billing& billing) noexcept
{
  const std::optional<GumBallPaySettings>& settings = billing.settings().providers().gumballpay();
  if (!settings)
  {
    return internal("GumBallPay is not configured");
  }
  // TODO(billing): every payment whose latest row is a link is read, all providers, and GumBallPay's kept, with
  // no limit (bug #16: deposit_refresh_thread.transactions_count is never read); kept. Today's query took the
  // uuids whose highest type id is 3, so after the poller's own conversion-failure row (8) a deposit is never
  // polled again (bug #11); the latest row's type does the same.
  const Outcome<std::vector<PaymentTransactionData>> pending = billing.storage().read<std::vector<PaymentTransactionData>>(
    [](BillingTx& tx)
    {
      return storage::latestRowsWithTypes(tx, {billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider});
    });
  if (!pending.ok())
  {
    return pending.failure;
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
      if (const std::optional<BillingFailure> failed = expireLink(billing, link))
      {
        return failed;
      }
      continue;
    }
    polled.push_back(link);
  }
  for (const PaymentTransactionData& link : polled)
  {
    const std::string orderId = link.payment_provider_transaction_id() ? std::string(link.payment_provider_transaction_id()->value()) : std::string();
    const Outcome<std::map<std::string, std::string>> answer = orderStatus(billing, *settings, link.uuid(), orderId);
    if (!answer.ok())
    {
      return answer.failure;
    }
    if (fieldOf(*answer.value, "type") != billing_api::toStringStd(billing_api::GumBallPayAnswerType::StatusResponse))
    {
      // TODO(billing): the error is read as error_code / error_message while Paynet sends error-code /
      // error-message, so both are always empty (bug #15); kept. Today: GumBallPayPp.cpp:765-771.
      return internal(billing_api::DepositErrorCode::DepositPreparationFailed,
                      link.uuid().value() + ", error code: " + fieldOf(*answer.value, "error_code") +
                        ", error message: " + fieldOf(*answer.value, "error_message"));
    }
    if (const std::optional<BillingFailure> failed = applyStatus(billing, *answer.value))
    {
      return failed;
    }
  }
  return std::nullopt;
}

} // namespace billing::providers::gumballpay
