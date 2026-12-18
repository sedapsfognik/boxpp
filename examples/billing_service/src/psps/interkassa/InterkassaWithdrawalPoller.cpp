#include "psps/interkassa/InterkassaWithdrawalPoller.hpp"

#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/withdrawals/WithdrawalNotices.hpp"
#include "generated/cpp/clients/InterkassaApiApiClient.hpp"
#include "generated/cpp/enums/InterkassaApiStatus.hpp"
#include "generated/cpp/enums/InterkassaApiStatusConversions.hpp"
#include "generated/cpp/enums/InterkassaWithdrawalCode.hpp"
#include "generated/cpp/enums/InterkassaWithdrawalCodeConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/psps/InterkassaWithdrawalListValidator.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodDataValidator.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/interkassa/InterkassaCheckouts.hpp"
#include "psps/interkassa/InterkassaClients.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <charconv>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <system_error>

namespace billing::psps::interkassa
{

namespace
{

// Every poller call uses the `br` checkout's headers, whatever the player's country (InterkassaP2PPp.cpp:670,
// 814, 985). TODO(billing): kept; a withdrawal made through another checkout is looked up in the wrong account.
constexpr std::string_view pollerGeo = "br";

bool isOk(const std::optional<std::string>& status) noexcept
{
  return status.has_value() && *status == billing_api::toStringStd(billing_api::InterkassaApiStatus::Ok);
}

/// Interkassa's id of the payout, from the latest row's stored answer: data[0].id, a decimal text (the
/// commented-out queue builder, InterkassaP2PPp.cpp:1213-1233). std::nullopt when it isn't there.
std::optional<std::uint64_t> getInterkassaId(const PaymentTransactionData& row) noexcept
{
  if (!row.psp_response())
  {
    return std::nullopt;
  }

  const nlohmann::json answer = nlohmann::json::parse(std::string(row.psp_response()->value()), nullptr, false);
  if (!answer.is_object())
  {
    return std::nullopt;
  }

  const auto data = answer.find("data");
  if (data == answer.end() || !data->is_array() || data->empty())
  {
    return std::nullopt;
  }

  const nlohmann::json& first = data->at(0);
  const auto id               = first.is_object() ? first.find("id") : first.end();
  if (!first.is_object() || id == first.end() || !id->is_string())
  {
    return std::nullopt;
  }

  const std::string text              = id->get<std::string>();
  std::uint64_t value                 = 0;
  const char* const end               = text.data() + text.size(); // NOLINT: from_chars takes a pointer range
  const std::from_chars_result parsed = std::from_chars(text.data(), end, value);
  if (parsed.ec != std::errc{} || parsed.ptr != end || text.empty())
  {
    return std::nullopt;
  }

  return value;
}

/// The latest rows of Interkassa withdrawals with one of `types`, up to withdrawal_poll_count of them.
boxpp::ServiceResult<std::vector<PaymentTransactionData>>
getPendingWithdrawals(BillingService& billing, const InterkassaSettings& settings, const std::vector<billing_api::TransactionType>& types) noexcept
{
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> latestRowsWithTypes = billing.getStorage().getLatestRowsWithTypes(types);
  if (!latestRowsWithTypes.ok())
  {
    return boxpp::ServiceResult<std::vector<PaymentTransactionData>>::ofError(boxpp::errorOf(latestRowsWithTypes));
  }

  // TODO(billing): today's LIMIT applied to every provider's rows before the provider was looked at.
  const std::uint64_t limit = settings.withdrawal_poll_count().value_or(100);
  std::vector<PaymentTransactionData> interkassa;
  for (const PaymentTransactionData& row : *latestRowsWithTypes.value)
  {
    if (row.psp_id() == billing_api::PspId::InterKassa && interkassa.size() < limit)
    {
      interkassa.push_back(row);
    }
  }

  return boxpp::ServiceResult<std::vector<PaymentTransactionData>>::of(interkassa);
}

/// GET by paymentNo with the `br` checkout's headers, required ok (approveWithdrawalRequestByPp's and
/// declineWithdrawalRequestByPp's first step): the answer as JSON text.
boxpp::ServiceResult<std::string> getWithdrawalAnswer(billing_api::InterkassaApiApiClient& api,
                                                      const InterkassaSettings& settings,
                                                      const InterkassaCheckout& checkout,
                                                      const boxpp::Uuid& uuid) noexcept
{
  const boxpp::ClientResult<InterkassaWithdrawalList> withdrawalsByPaymentNo =
    api.getWithdrawalsByPaymentNo({.paymentNo = uuid}, settings.api_key(), checkout.id());

  if (!withdrawalsByPaymentNo.data || !isOk(withdrawalsByPaymentNo.data->status()))
  {
    return boxpp::ServiceResult<std::string>::ofError(
      internal("failed to get withdrawal transaction information from InterKassa by " + std::string(uuid.value()) + " payment No"));
  }

  return boxpp::ServiceResult<std::string>::of(getJson<InterkassaWithdrawalList, InterkassaWithdrawalListValidator>(*withdrawalsByPaymentNo.data));
}

/// Today's savePaymentMethod of the poller: the GET's answer kept as a payment method's data, found again by
/// it. TODO(billing): a provider's answer stored as a payment method (bug B21); kept.
boxpp::ServiceResult<PlayerPaymentMethodData> answerAsMethod(BillingTx& tx, const PaymentTransactionData& row, const std::string& answer) noexcept
{
  const boxpp::CreateResult<NewPlayerPaymentMethodData> method = NewPlayerPaymentMethodDataValidator::create({
    .player_id       = row.player_id(),
    .psp_id          = billing_api::PspId::InterKassa,
    .data            = payments::getPayload(answer),
    .payment_account = std::nullopt,
  });

  if (!method.model)
  {
    return boxpp::ServiceResult<PlayerPaymentMethodData>::ofError(internal("NewPlayerPaymentMethodData: " + method.error.value_or("")));
  }

  return boxpp::ServiceResult<PlayerPaymentMethodData>::of(tx.savePaymentMethodByData(*method.model));
}

/// The next row of a polled withdrawal: `pending`'s payment, player and money, the new type.
boxpp::ServiceResult<NewPaymentTransactionData> getPolledRow(const PaymentTransactionData& pending,
                                                             billing_api::TransactionType type,
                                                             std::int64_t cents,
                                                             const billing_api::PlayerPaymentMethodId& method,
                                                             const std::optional<std::string>& request,
                                                             const std::string& response) noexcept
{
  const std::optional<billing_api::Cents> amount     = payments::getCents(cents);
  const std::optional<billing_api::CentsOrZero> zero = payments::getCentsOrZero(0);
  if (!amount || !zero)
  {
    return boxpp::ServiceResult<NewPaymentTransactionData>::ofError(internal("an Interkassa withdrawal amount is out of range"));
  }

  return payments::getNewRow(NewPaymentTransactionData::Fields{
    .uuid                     = pending.uuid(),
    .player_id                = pending.player_id(),
    .type_id                  = type,
    .money_type_id            = pending.money_type_id(),
    .currency_id              = pending.currency_id(),
    .amount                   = *amount,
    .fee                      = *zero,
    .country_tax              = *zero,
    .resolution_id            = std::nullopt,
    .psp_id                   = billing_api::PspId::InterKassa,
    .player_payment_method_id = method,
    .psp_transaction_id       = std::nullopt,
    .request_to_psp           = request ? std::optional<billing_api::PspPayload>(payments::getPayload(*request)) : std::nullopt,
    .psp_response             = payments::getPayload(response),
    .commentary               = std::nullopt,
  });
}

/// The payment's latest row, locked, when it is still `pending` (another worker or a manager may have moved
/// it). TODO(billing): review — changed from today: today's poller wrote without a lock or a check.
boxpp::ServiceResult<bool> stillPending(BillingTx& tx, const PaymentTransactionData& pending) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(pending.uuid());
  if (!latestRowLocked.ok())
  {
    return boxpp::ServiceResult<bool>::ofError(boxpp::errorOf(latestRowLocked));
  }

  return boxpp::ServiceResult<bool>::of(latestRowLocked.value->has_value() && (*latestRowLocked.value)->id() == pending.id());
}

/// Today's approveWithdrawalRequestByPp (InterkassaP2PPp.cpp:806-975): the payout made.
std::optional<boxpp::ServiceError> approvePayout(BillingService& billing,
                                                 billing_api::InterkassaApiApiClient& api,
                                                 const InterkassaSettings& settings,
                                                 const InterkassaCheckout& checkout,
                                                 const PaymentTransactionData& pending) noexcept
{
  const boxpp::ServiceResult<std::string> withdrawalAnswer = getWithdrawalAnswer(api, settings, checkout, pending.uuid());
  if (!withdrawalAnswer.ok())
  {
    return badRequest(billing_api::WithdrawalErrorCode::InterKassaWithdrawalApprovalFailed, withdrawalAnswer.error->message());
  }

  const boxpp::ServiceResult<std::int64_t> converted = billing.getExchange().toBase(pending.amount().value(), pending.currency_id());

  const boxpp::ServiceResult<bool> written = billing.getStorage().write<bool>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<bool>
    {
      const boxpp::ServiceResult<bool> pendingStill = stillPending(tx, pending);
      if (!pendingStill.ok() || !*pendingStill.value)
      {
        return pendingStill;
      }

      const boxpp::ServiceResult<PlayerPaymentMethodData> method = answerAsMethod(tx, pending, *withdrawalAnswer.value);
      if (!method.ok())
      {
        return boxpp::ServiceResult<bool>::ofError(*method.error);
      }

      if (!converted.ok())
      {
        // Recorded (pending → available, WithdrawalCurrencyFromPpCurrencyConversionFail) and the approval fails.
        const boxpp::ServiceResult<NewPaymentTransactionData> failed =
          getPolledRow(pending,
                       billing_api::TransactionType::WithdrawalConversionFromPaymentProviderCurrencyFailed,
                       pending.amount().value(),
                       method.value->id(),
                       std::nullopt,
                       *withdrawalAnswer.value);

        if (!failed.ok())
        {
          return boxpp::ServiceResult<bool>::ofError(*failed.error);
        }

        const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(
          tx,
          billing.getSettings(),
          *failed.value,
          [](const PaymentTransactionData& row)
          {
            return ledger::withdrawalReturned(row, row.amount().value(), billing_api::UpdateBalanceReason::WithdrawalCurrencyFromPpCurrencyConversionFail);
          });

        return recorded.ok() ? boxpp::ServiceResult<bool>::of(false) : boxpp::ServiceResult<bool>::ofError(*recorded.error);
      }

      const boxpp::ServiceResult<NewPaymentTransactionData> polledRow = getPolledRow(pending,
                                                                                     billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider,
                                                                                     *converted.value,
                                                                                     method.value->id(),
                                                                                     std::nullopt,
                                                                                     *withdrawalAnswer.value);

      if (!polledRow.ok())
      {
        return boxpp::ServiceResult<bool>::ofError(*polledRow.error);
      }

      const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(tx,
                                                                                     billing.getSettings(),
                                                                                     *polledRow.value,
                                                                                     [](const PaymentTransactionData& row)
                                                                                     {
                                                                                       return ledger::withdrawalPaid(row, row.amount().value(), 0, 0);
                                                                                     });

      if (!recorded.ok())
      {
        return boxpp::ServiceResult<bool>::ofError(*recorded.error);
      }

      const std::optional<billing_api::CentsOrZero> delta = payments::getCentsOrZero(recorded.value->amount().value());

      const boxpp::CreateResult<FundsOrZero> funds = delta ? FundsOrZeroValidator::create({
                                                               .money_type_id = recorded.value->money_type_id(),
                                                               .currency_id   = recorded.value->currency_id(),
                                                               .amount        = *delta,
                                                             })
                                                           : boxpp::CreateResult<FundsOrZero>{};

      const std::optional<boxpp::ServiceError> noticed =
        withdrawals::notifyBalanceUpdated(tx,
                                          billing.getSettings(),
                                          BalanceUpdated::Fields{
                                            .player_id        = pending.player_id(),
                                            .reason           = billing_api::UpdateBalanceReason::WithdrawalApproveByPp,
                                            .transaction_uuid = pending.uuid(),
                                            .psp_id           = billing_api::PspId::InterKassa,
                                            .delta            = funds.model ? std::optional<FundsOrZero>(*funds.model) : std::nullopt,
                                            .bonuses_updated  = false,
                                          });

      return noticed ? boxpp::ServiceResult<bool>::ofError(*noticed) : boxpp::ServiceResult<bool>::of(true);
    });

  if (!written.ok())
  {
    return badRequest(billing_api::WithdrawalErrorCode::InterKassaWithdrawalApprovalFailed, written.error->message());
  }

  if (!converted.ok())
  {
    return badRequest(billing_api::WithdrawalErrorCode::InterKassaWithdrawalApprovalFailed, "to base currency funds: " + converted.error->message());
  }

  return std::nullopt;
}

/// Today's declineWithdrawalRequestByPp (InterkassaP2PPp.cpp:977-1094): the payout declined as `type`, the
/// money back to available (Interkassa's own refund: the amount only, BalanceController.cpp:355-360).
std::optional<boxpp::ServiceError> declinePayout(BillingService& billing,
                                                 billing_api::InterkassaApiApiClient& api,
                                                 const InterkassaSettings& settings,
                                                 const InterkassaCheckout& checkout,
                                                 const PaymentTransactionData& pending,
                                                 billing_api::TransactionType type,
                                                 const std::string& reason) noexcept
{
  const boxpp::ServiceResult<std::string> withdrawalAnswer = getWithdrawalAnswer(api, settings, checkout, pending.uuid());
  if (!withdrawalAnswer.ok())
  {
    return badRequest(billing_api::WithdrawalErrorCode::InterKassaWithdrawalDeclinationFailed, withdrawalAnswer.error->message());
  }

  const boxpp::ServiceResult<bool> written = billing.getStorage().write<bool>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<bool>
    {
      const boxpp::ServiceResult<bool> pendingStill = stillPending(tx, pending);
      if (!pendingStill.ok() || !*pendingStill.value)
      {
        return pendingStill;
      }

      const boxpp::ServiceResult<PlayerPaymentMethodData> method = answerAsMethod(tx, pending, *withdrawalAnswer.value);
      if (!method.ok())
      {
        return boxpp::ServiceResult<bool>::ofError(*method.error);
      }

      // The GET's answer is the request column and the reason the response, as today.
      const boxpp::ServiceResult<NewPaymentTransactionData> declined =
        getPolledRow(pending, type, pending.amount().value(), method.value->id(), *withdrawalAnswer.value, reason);

      if (!declined.ok())
      {
        return boxpp::ServiceResult<bool>::ofError(*declined.error);
      }

      const boxpp::ServiceResult<PaymentTransactionData> recorded =
        payments::record(tx,
                         billing.getSettings(),
                         *declined.value,
                         [](const PaymentTransactionData& row)
                         {
                           return ledger::withdrawalReturned(row, row.amount().value(), billing_api::UpdateBalanceReason::WithdrawalRequestDeclineByPp);
                         });

      if (!recorded.ok())
      {
        return boxpp::ServiceResult<bool>::ofError(*recorded.error);
      }

      const std::optional<boxpp::ServiceError> noticed =
        withdrawals::notifyBalanceUpdated(tx,
                                          billing.getSettings(),
                                          BalanceUpdated::Fields{
                                            .player_id        = pending.player_id(),
                                            .reason           = billing_api::UpdateBalanceReason::WithdrawalRequestDeclineByPp,
                                            .transaction_uuid = pending.uuid(),
                                            .psp_id           = billing_api::PspId::InterKassa,
                                            .bonuses_updated  = false,
                                          });

      return noticed ? boxpp::ServiceResult<bool>::ofError(*noticed) : boxpp::ServiceResult<bool>::of(true);
    });

  if (!written.ok())
  {
    return badRequest(billing_api::WithdrawalErrorCode::InterKassaWithdrawalDeclinationFailed, written.error->message());
  }

  return std::nullopt;
}

} // namespace

std::optional<boxpp::ServiceError> checkWithdrawalStatuses(BillingService& billing) noexcept
{
  const std::optional<InterkassaSettings>& settings              = billing.getSettings().psps().interkassa();
  const std::shared_ptr<billing_api::InterkassaApiApiClient> api = withdrawApiClient(billing);
  if (!settings || !api)
  {
    return internal("InterKassa is not configured");
  }

  const std::optional<InterkassaCheckout> checkoutFor = getCheckoutFor(*settings, pollerGeo);
  if (!checkoutFor)
  {
    return internal("no such 'br' geo found in Interkassa settings");
  }

  const boxpp::ServiceResult<std::vector<PaymentTransactionData>> pending =
    getPendingWithdrawals(billing, *settings, {billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider});

  if (!pending.ok())
  {
    return *pending.error;
  }

  for (const PaymentTransactionData& row : *pending.value)
  {
    const std::optional<std::uint64_t> interkassaId = getInterkassaId(row);
    if (!interkassaId)
    {
      spdlog::error("[billing] Interkassa withdrawal {}: no data[0].id in its stored answer", std::string(row.uuid().value()));
      continue;
    }

    const boxpp::ClientResult<InterkassaWithdrawalInfo> withdrawal =
      api->getWithdrawal({.transaction_id = *interkassaId}, settings->api_key(), checkoutFor->id());

    if (!withdrawal.data)
    {
      spdlog::error("[billing] Interkassa withdrawal {}: {}", std::string(row.uuid().value()), withdrawal.error.value_or(""));
      continue;
    }

    if (!isOk(withdrawal.data->status()))
    {
      continue;
    }

    const std::int64_t code = withdrawal.data->code().value_or(0);
    // TODO(billing): today a missing code read as 0, a payout made; kept.
    const bool paid    = code == static_cast<std::int64_t>(billing_api::toInt(billing_api::InterkassaWithdrawalCode::Paid));
    const bool waiting = code == static_cast<std::int64_t>(billing_api::toInt(billing_api::InterkassaWithdrawalCode::Pending));
    if (waiting)
    {
      continue;
    }

    const std::optional<boxpp::ServiceError> settled = paid ? approvePayout(billing, *api, *settings, *checkoutFor, row)
                                                            : declinePayout(billing,
                                                                            *api,
                                                                            *settings,
                                                                            *checkoutFor,
                                                                            row,
                                                                            billing_api::TransactionType::WithdrawalRequestDeclinedByPaymentProvider,
                                                                            "Withdrawal transaction request got declined by InterKassa");

    if (settled)
    {
      spdlog::error("[billing] Interkassa withdrawal {}: {}", std::string(row.uuid().value()), settled->message());
    }
  }

  return std::nullopt;
}

std::optional<boxpp::ServiceError> declineExpiredWithdrawals(BillingService& billing) noexcept
{
  const std::optional<InterkassaSettings>& settings              = billing.getSettings().psps().interkassa();
  const std::shared_ptr<billing_api::InterkassaApiApiClient> api = withdrawApiClient(billing);
  if (!settings || !api)
  {
    return internal("InterKassa is not configured");
  }

  const std::optional<InterkassaCheckout> checkoutFor = getCheckoutFor(*settings, pollerGeo);
  if (!checkoutFor)
  {
    return internal("no such 'br' geo found in Interkassa settings");
  }

  if (!settings->withdrawal_confirm_window_ms())
  {
    return internal("InterKassa's withdrawal_confirm_window_ms is not configured");
  }

  const std::chrono::system_clock::time_point now = std::chrono::system_clock::now();

  const std::chrono::system_clock::time_point from =
    std::chrono::floor<std::chrono::days>(now - std::chrono::milliseconds(*settings->withdrawal_confirm_window_ms()));

  const std::chrono::system_clock::time_point to = std::chrono::floor<std::chrono::days>(now) + std::chrono::days(1);

  const boxpp::ServiceResult<std::vector<PaymentTransactionData>> pending =
    getPendingWithdrawals(billing,
                          *settings,
                          {
                            billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider,
                            billing_api::TransactionType::WithdrawalRequestedByPlayer,
                            billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider,
                          });

  if (!pending.ok())
  {
    return *pending.error;
  }

  for (const PaymentTransactionData& row : *pending.value)
  {
    if (row.created_at() < from || row.created_at() >= to)
    {
      continue;
    }

    // Today's queue builder required Interkassa's id in the row's answer for these too.
    if (!getInterkassaId(row))
    {
      spdlog::error("[billing] Interkassa withdrawal {}: no data[0].id in its stored answer", std::string(row.uuid().value()));
      continue;
    }

    const std::optional<boxpp::ServiceError> declined = declinePayout(billing,
                                                                      *api,
                                                                      *settings,
                                                                      *checkoutFor,
                                                                      row,
                                                                      billing_api::TransactionType::WithdrawalRequestApprovalPeriodExpired,
                                                                      "InterKassa did not approve withdrawal transaction for allowed number of days");

    if (declined)
    {
      spdlog::error("[billing] Interkassa withdrawal {}: {}", std::string(row.uuid().value()), declined->message());
    }
  }

  return std::nullopt;
}

} // namespace billing::psps::interkassa
