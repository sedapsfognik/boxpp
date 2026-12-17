#include "billing/psps/house/InternalWebhooks.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/psps/house/InternalDepositOrder.hpp"
#include "billing/psps/house/InternalRows.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodDataValidator.hpp"

#include <string>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::house
{

namespace
{

/// The body's `transaction_uuid`, "" when it has none or it isn't a string (today's body.value(…, "")).
/// TODO(billing): a non-string uuid made today's value() throw (a 500); here it is "" (a 400).
/// Today: InternalPp.cpp:226.
std::string transactionUuidOf(const std::string& bodyText) noexcept
{
  const nlohmann::json body = nlohmann::json::parse(bodyText, nullptr, false);
  if (body.is_discarded() || !body.is_object())
  {
    return "";
  }

  const nlohmann::json::const_iterator uuid = body.find("transaction_uuid");
  if (uuid == body.end() || !uuid->is_string())
  {
    return "";
  }

  return uuid->get<std::string>();
}

/// The Internal method a deposit is approved with: today's find-or-insert keyed on the data, "" here.
boxpp::ServiceResult<PlayerPaymentMethodData> internalPaymentMethod(BillingTx& tx, const billing_api::PlayerId& player) noexcept
{
  const boxpp::CreateResult<NewPlayerPaymentMethodData> method = NewPlayerPaymentMethodDataValidator::create({
    .player_id       = player,
    .psp_id          = billing_api::PspId::Internal,
    .data            = payments::payload(""),
    .payment_account = std::nullopt,
  });

  if (!method.model)
  {
    return boxpp::ServiceResult<PlayerPaymentMethodData>::ofError(
      billing::internal("an Internal payment method breaks its model: " + method.error.value_or("")));
  }

  return boxpp::ServiceResult<PlayerPaymentMethodData>::of(tx.savePaymentMethodByData(*method.model));
}

/// The approved row's money as a notice's delta.
std::optional<FundsOrZero> deltaOf(const PaymentTransactionData& approved) noexcept
{
  const std::optional<billing_api::CentsOrZero> amount = payments::centsOrZero(approved.amount().value());
  if (!amount)
  {
    return std::nullopt;
  }

  return expectValid(FundsOrZeroValidator::create({
                       .money_type_id = approved.money_type_id(),
                       .currency_id   = approved.currency_id(),
                       .amount        = *amount,
                     }),
                     "FundsOrZero");
}

/// Today's notifyBalanceUpdated(DepositApproveByPp, …, delta, depositBonusDelta) + notifyBonusesUpdated.
std::optional<boxpp::ServiceError> notifyApproved(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& approved) noexcept
{
  // TODO(billing): today's delta is the amount plus the deposit promo processDepositPromo credited before the
  // row (InternalPp.cpp:298, bug 10.31: not rolled back with it), and the notice carries the amount again as
  // deposit_bonus_delta. The promo is account_service's now (it reacts to the deposit's events), so the delta is
  // the amount alone and BalanceUpdated has no deposit_bonus_delta. Today: InternalPp.cpp:298, 324-331;
  // DepositAPI.cpp:1075-1086.
  const BalanceUpdated notice = expectValid(BalanceUpdatedValidator::create({
                                              .player_id         = approved.player_id(),
                                              .reason            = billing_api::UpdateBalanceReason::DepositApproveByPp,
                                              .transaction_uuid  = approved.uuid(),
                                              .psp_id            = billing_api::PspId::Internal,
                                              .delta             = deltaOf(approved),
                                              .card_holder_name  = std::nullopt,
                                              .phone_number      = std::nullopt,
                                              .crypto_wallet     = std::nullopt,
                                              .failure_reason_id = std::nullopt,
                                              .resolution_id     = std::nullopt,
                                              .bonuses_updated   = true,
                                            }),
                                            "BalanceUpdated");
  return events::balanceUpdated(tx, settings, notice);
}

} // namespace

std::optional<boxpp::ServiceError> recordDepositApproval(BillingService& billing, const InternalDepositWebhook& webhook) noexcept
{
  const std::string uuidText                 = transactionUuidOf(webhook.body());
  const std::string notFound                 = "failed to find transaction by uuid: " + uuidText;
  const boxpp::ValueResult<boxpp::Uuid> uuid = boxpp::Uuid::create(uuidText);
  if (!uuid.value)
  {
    return badRequest(notFound);
  }

  const std::optional<boxpp::ServiceError> failed = billing.storage().writeStatus(
    [&billing, &webhook, &uuid, &notFound](BillingTx& tx) -> std::optional<boxpp::ServiceError>
    {
      // TODO(billing): review — changed from today: the payment is locked before its order is checked, so two
      // concurrent approvals can't both credit (bug B9; today an unlocked read). Today: InternalPp.cpp:231-246.
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(*uuid.value);
      if (!latest.ok())
      {
        return boxpp::asServiceError(boxpp::errorOf(latest));
      }

      if (!latest.value->has_value())
      {
        return badRequest(notFound);
      }

      const PaymentTransactionData& previous  = **latest.value;
      const billing_api::TransactionType next = billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
      if (!depositOrderAllowed(previous.type_id(), next))
      {
        return badRequest(depositOrderRefusal(previous.type_id(), next, *uuid.value));
      }

      // TODO(billing): the payment's provider isn't checked: any deposit at LinkGenerated, of any provider, is
      // approved as Internal and credited without payment (bug B2); kept, now that only the admin API key
      // reaches it. Today: InternalPp.cpp:248-263.
      // TODO(billing): review — changed from today: today the method's find-or-insert swallows its errors (the
      // row is then written without a method); here an error fails the approval. Today: InternalPp.cpp:265-302.
      const boxpp::ServiceResult<PlayerPaymentMethodData> method = internalPaymentMethod(tx, previous.player_id());
      if (!method.ok())
      {
        return method.error;
      }

      // TODO(billing): the money type is RealMoney whatever the deposit's is, the currency and amount the latest
      // row's; kept. The provider's transaction id is today's "" (no id here). Today: InternalPp.cpp:261-262, 311.
      const boxpp::ServiceResult<NewPaymentTransactionData> row = internalRow(billing_api::PspId::Internal,
                                                                              *uuid.value,
                                                                              previous.player_id(),
                                                                              next,
                                                                              billing_api::MoneyType::RealMoney,
                                                                              previous.currency_id(),
                                                                              previous.amount().value(),
                                                                              method.value->id(),
                                                                              std::nullopt,
                                                                              webhook.body());
      if (!row.ok())
      {
        return row.error;
      }

      const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(tx,
                                                                                     billing.settings(),
                                                                                     *row.value,
                                                                                     [](const PaymentTransactionData& stored)
                                                                                     {
                                                                                       return ledger::depositApproved(stored, stored.amount().value());
                                                                                     });

      if (!recorded.ok())
      {
        return recorded.error;
      }

      return notifyApproved(tx, billing.settings(), *recorded.value);
    });

  if (failed)
  {
    return failed;
  }

  return std::nullopt;
}

} // namespace billing::psps::house
