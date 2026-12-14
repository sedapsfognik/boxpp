#include "billing/providers/interkassa/InterkassaWithdrawalPoller.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/core/Outcome.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/providers/interkassa/InterkassaCheckouts.hpp"
#include "billing/providers/interkassa/InterkassaClients.hpp"
#include "billing/storage/PaymentMethods.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "billing/withdrawals/WithdrawalNotices.hpp"
#include "generated/cpp/clients/InterkassaApiApiClient.hpp"
#include "generated/cpp/enums/InterkassaApiStatus.hpp"
#include "generated/cpp/enums/InterkassaApiStatusConversions.hpp"
#include "generated/cpp/enums/InterkassaWithdrawalCode.hpp"
#include "generated/cpp/enums/InterkassaWithdrawalCodeConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/providers/InterkassaWithdrawalListValidator.hpp"
#include "generated/cpp/models/providers/InterkassaWithdrawalPathValidator.hpp"
#include "generated/cpp/models/providers/InterkassaWithdrawalsQueryValidator.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodDataValidator.hpp"

#include <charconv>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <system_error>

namespace billing::providers::interkassa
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
std::optional<std::uint64_t> interkassaIdOf(const PaymentTransactionData& row) noexcept
{
  if (!row.payment_provider_response())
  {
    return std::nullopt;
  }
  const nlohmann::json answer = nlohmann::json::parse(std::string(row.payment_provider_response()->value()), nullptr, false);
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
Outcome<std::vector<PaymentTransactionData>>
pendingWithdrawals(Billing& billing, const InterkassaSettings& settings, const std::vector<billing_api::TransactionType>& types) noexcept
{
  const Outcome<std::vector<PaymentTransactionData>> rows = billing.storage().read<std::vector<PaymentTransactionData>>(
    [&types](BillingTx& tx)
    {
      return storage::latestRowsWithTypes(tx, types);
    });
  if (!rows.ok())
  {
    return rows;
  }
  // TODO(billing): today's LIMIT applied to every provider's rows before the provider was looked at.
  const std::uint64_t limit = settings.withdrawal_poll_count().value_or(100);
  std::vector<PaymentTransactionData> interkassa;
  for (const PaymentTransactionData& row : *rows.value)
  {
    if (row.psp_id() == billing_api::PspId::InterKassa && interkassa.size() < limit)
    {
      interkassa.push_back(row);
    }
  }
  return Outcome<std::vector<PaymentTransactionData>>::of(interkassa);
}

/// GET by paymentNo with the `br` checkout's headers, required ok (approveWithdrawalRequestByPp's and
/// declineWithdrawalRequestByPp's first step): the answer as JSON text.
Outcome<std::string> withdrawalAnswer(billing_api::InterkassaApiApiClient& api,
                                      const InterkassaSettings& settings,
                                      const InterkassaCheckout& checkout,
                                      const boxpp::Uuid& uuid) noexcept
{
  const boxpp::CreateResult<InterkassaWithdrawalsQuery> query =
    InterkassaWithdrawalsQueryValidator::create(InterkassaWithdrawalsQuery::Fields{.paymentNo = uuid});
  if (!query.model)
  {
    return Outcome<std::string>::fail(internal("InterkassaWithdrawalsQuery: " + query.error.value_or("")));
  }
  const boxpp::ClientResult<InterkassaWithdrawalList> found = api.withdrawalsByPaymentNo(*query.model, settings.api_key(), checkout.id());
  if (!found.data || !isOk(found.data->status()))
  {
    return Outcome<std::string>::fail(
      internal("failed to get withdrawal transaction information from InterKassa by " + std::string(uuid.value()) + " payment No"));
  }
  return Outcome<std::string>::of(jsonOf<InterkassaWithdrawalList, InterkassaWithdrawalListValidator>(*found.data));
}

/// Today's savePaymentMethod of the poller: the GET's answer kept as a payment method's data, found again by
/// it. TODO(billing): a provider's answer stored as a payment method (bug B21); kept.
Outcome<PlayerPaymentMethodData> answerAsMethod(BillingTx& tx, const PaymentTransactionData& row, const std::string& answer) noexcept
{
  const boxpp::CreateResult<NewPlayerPaymentMethodData> method = NewPlayerPaymentMethodDataValidator::create(NewPlayerPaymentMethodData::Fields{
    .player_id       = row.player_id(),
    .psp_id          = billing_api::PspId::InterKassa,
    .data            = payments::payload(answer),
    .payment_account = std::nullopt,
  });
  if (!method.model)
  {
    return Outcome<PlayerPaymentMethodData>::fail(internal("NewPlayerPaymentMethodData: " + method.error.value_or("")));
  }
  return storage::savePaymentMethodByData(tx, *method.model);
}

/// The next row of a polled withdrawal: `pending`'s payment, player and money, the new type.
Outcome<NewPaymentTransactionData> polledRow(const PaymentTransactionData& pending,
                                             billing_api::TransactionType type,
                                             std::int64_t cents,
                                             const billing_api::PlayerPaymentMethodId& method,
                                             const std::optional<std::string>& request,
                                             const std::string& response) noexcept
{
  const std::optional<billing_api::Cents> amount     = payments::cents(cents);
  const std::optional<billing_api::CentsOrZero> zero = payments::centsOrZero(0);
  if (!amount || !zero)
  {
    return Outcome<NewPaymentTransactionData>::fail(internal("an Interkassa withdrawal amount is out of range"));
  }
  return payments::newRow(NewPaymentTransactionData::Fields{
    .uuid                            = pending.uuid(),
    .player_id                       = pending.player_id(),
    .type_id                         = type,
    .money_type_id                   = pending.money_type_id(),
    .currency_id                     = pending.currency_id(),
    .amount                          = *amount,
    .fee                             = *zero,
    .country_tax                     = *zero,
    .resolution_id                   = std::nullopt,
    .psp_id                          = billing_api::PspId::InterKassa,
    .player_payment_method_id        = method,
    .payment_provider_transaction_id = std::nullopt,
    .request_to_payment_provider     = request ? std::optional<billing_api::ProviderPayload>(payments::payload(*request)) : std::nullopt,
    .payment_provider_response       = payments::payload(response),
    .commentary                      = std::nullopt,
  });
}

/// The payment's latest row, locked, when it is still `pending` (another worker or a manager may have moved
/// it). TODO(billing): review — changed from today: today's poller wrote without a lock or a check.
Outcome<bool> stillPending(BillingTx& tx, const PaymentTransactionData& pending) noexcept
{
  const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, pending.uuid());
  if (!latest.ok())
  {
    return Outcome<bool>::fail(*latest.failure);
  }
  return Outcome<bool>::of(latest.value->has_value() && (*latest.value)->id() == pending.id());
}

/// Today's approveWithdrawalRequestByPp (InterkassaP2PPp.cpp:806-975): the payout made.
std::optional<Failure> approvePayout(Billing& billing,
                                     billing_api::InterkassaApiApiClient& api,
                                     const InterkassaSettings& settings,
                                     const InterkassaCheckout& checkout,
                                     const PaymentTransactionData& pending) noexcept
{
  const Outcome<std::string> answer = withdrawalAnswer(api, settings, checkout, pending.uuid());
  if (!answer.ok())
  {
    return badRequest(billing_api::WithdrawalErrorCode::InterKassaWithdrawalApprovalFailed, answer.failure->description());
  }
  const Outcome<std::int64_t> converted = billing.exchange().toBase(pending.amount().value(), pending.currency_id());
  const Outcome<bool> written           = billing.storage().write<bool>(
    [&](BillingTx& tx) -> Outcome<bool>
    {
      const Outcome<bool> pendingStill = stillPending(tx, pending);
      if (!pendingStill.ok() || !*pendingStill.value)
      {
        return pendingStill;
      }
      const Outcome<PlayerPaymentMethodData> method = answerAsMethod(tx, pending, *answer.value);
      if (!method.ok())
      {
        return Outcome<bool>::fail(*method.failure);
      }
      if (!converted.ok())
      {
        // Recorded (pending → available, WithdrawalCurrencyFromPpCurrencyConversionFail) and the approval fails.
        const Outcome<NewPaymentTransactionData> failed = polledRow(pending,
                                                                    billing_api::TransactionType::WithdrawalConversionFromPaymentProviderCurrencyFailed,
                                                                    pending.amount().value(),
                                                                    method.value->id(),
                                                                    std::nullopt,
                                                                    *answer.value);
        if (!failed.ok())
        {
          return Outcome<bool>::fail(*failed.failure);
        }
        const Outcome<PaymentTransactionData> recorded = payments::record(
          tx,
          billing.settings(),
          *failed.value,
          [](const PaymentTransactionData& row)
          {
            return ledger::withdrawalReturned(row, row.amount().value(), billing_api::UpdateBalanceReason::WithdrawalCurrencyFromPpCurrencyConversionFail);
          });
        return recorded.ok() ? Outcome<bool>::of(false) : Outcome<bool>::fail(*recorded.failure);
      }
      const Outcome<NewPaymentTransactionData> paid = polledRow(
        pending, billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider, *converted.value, method.value->id(), std::nullopt, *answer.value);
      if (!paid.ok())
      {
        return Outcome<bool>::fail(*paid.failure);
      }
      const Outcome<PaymentTransactionData> recorded = payments::record(tx,
                                                                        billing.settings(),
                                                                        *paid.value,
                                                                        [](const PaymentTransactionData& row)
                                                                        {
                                                                          return ledger::withdrawalPaid(row, row.amount().value(), 0, 0);
                                                                        });
      if (!recorded.ok())
      {
        return Outcome<bool>::fail(*recorded.failure);
      }
      const std::optional<billing_api::CentsOrZero> delta = payments::centsOrZero(recorded.value->amount().value());
      const boxpp::CreateResult<FundsOrZero> funds        = delta ? FundsOrZeroValidator::create(FundsOrZero::Fields{
                                                                                .money_type_id = recorded.value->money_type_id(),
                                                                                .currency_id   = recorded.value->currency_id(),
                                                                                .amount        = *delta,
                                                             })
                                                                            : boxpp::CreateResult<FundsOrZero>{};
      const std::optional<Failure> noticed                = withdrawals::notifyBalanceUpdated(tx,
                                                                               billing.settings(),
                                                                               BalanceUpdated::Fields{
                                                                                                          .player_id        = pending.player_id(),
                                                                                                          .reason           = billing_api::UpdateBalanceReason::WithdrawalApproveByPp,
                                                                                                          .transaction_uuid = pending.uuid(),
                                                                                                          .psp_id           = billing_api::PspId::InterKassa,
                                                                                                          .delta = funds.model ? std::optional<FundsOrZero>(*funds.model) : std::nullopt,
                                                                                                          .bonuses_updated = false,
                                                                               });
      return noticed ? Outcome<bool>::fail(*noticed) : Outcome<bool>::of(true);
    });
  if (!written.ok())
  {
    return badRequest(billing_api::WithdrawalErrorCode::InterKassaWithdrawalApprovalFailed, written.failure->description());
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), pending.uuid());
  if (!converted.ok())
  {
    return badRequest(billing_api::WithdrawalErrorCode::InterKassaWithdrawalApprovalFailed, "to base currency funds: " + converted.failure->description());
  }
  return std::nullopt;
}

/// Today's declineWithdrawalRequestByPp (InterkassaP2PPp.cpp:977-1094): the payout declined as `type`, the
/// money back to available (Interkassa's own refund: the amount only, BalanceController.cpp:355-360).
std::optional<Failure> declinePayout(Billing& billing,
                                     billing_api::InterkassaApiApiClient& api,
                                     const InterkassaSettings& settings,
                                     const InterkassaCheckout& checkout,
                                     const PaymentTransactionData& pending,
                                     billing_api::TransactionType type,
                                     const std::string& reason) noexcept
{
  const Outcome<std::string> answer = withdrawalAnswer(api, settings, checkout, pending.uuid());
  if (!answer.ok())
  {
    return badRequest(billing_api::WithdrawalErrorCode::InterKassaWithdrawalDeclinationFailed, answer.failure->description());
  }
  const Outcome<bool> written = billing.storage().write<bool>(
    [&](BillingTx& tx) -> Outcome<bool>
    {
      const Outcome<bool> pendingStill = stillPending(tx, pending);
      if (!pendingStill.ok() || !*pendingStill.value)
      {
        return pendingStill;
      }
      const Outcome<PlayerPaymentMethodData> method = answerAsMethod(tx, pending, *answer.value);
      if (!method.ok())
      {
        return Outcome<bool>::fail(*method.failure);
      }
      // The GET's answer is the request column and the reason the response, as today.
      const Outcome<NewPaymentTransactionData> declined = polledRow(pending, type, pending.amount().value(), method.value->id(), *answer.value, reason);
      if (!declined.ok())
      {
        return Outcome<bool>::fail(*declined.failure);
      }
      const Outcome<PaymentTransactionData> recorded =
        payments::record(tx,
                         billing.settings(),
                         *declined.value,
                         [](const PaymentTransactionData& row)
                         {
                           return ledger::withdrawalReturned(row, row.amount().value(), billing_api::UpdateBalanceReason::WithdrawalRequestDeclineByPp);
                         });
      if (!recorded.ok())
      {
        return Outcome<bool>::fail(*recorded.failure);
      }
      const std::optional<Failure> noticed = withdrawals::notifyBalanceUpdated(tx,
                                                                               billing.settings(),
                                                                               BalanceUpdated::Fields{
                                                                                 .player_id = pending.player_id(),
                                                                                 .reason    = billing_api::UpdateBalanceReason::WithdrawalRequestDeclineByPp,
                                                                                 .transaction_uuid = pending.uuid(),
                                                                                 .psp_id           = billing_api::PspId::InterKassa,
                                                                                 .bonuses_updated  = false,
                                                                               });
      return noticed ? Outcome<bool>::fail(*noticed) : Outcome<bool>::of(true);
    });
  if (!written.ok())
  {
    return badRequest(billing_api::WithdrawalErrorCode::InterKassaWithdrawalDeclinationFailed, written.failure->description());
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), pending.uuid());
  return std::nullopt;
}

} // namespace

std::optional<Failure> checkWithdrawalStatuses(Billing& billing) noexcept
{
  const std::optional<InterkassaSettings>& settings              = billing.settings().providers().interkassa();
  const std::shared_ptr<billing_api::InterkassaApiApiClient> api = withdrawApiClient(billing);
  if (!settings || !api)
  {
    return internal("InterKassa is not configured");
  }
  const std::optional<InterkassaCheckout> checkout = checkoutFor(*settings, pollerGeo);
  if (!checkout)
  {
    return internal("no such 'br' geo found in Interkassa settings");
  }
  const Outcome<std::vector<PaymentTransactionData>> pending =
    pendingWithdrawals(billing, *settings, {billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider});
  if (!pending.ok())
  {
    return *pending.failure;
  }
  for (const PaymentTransactionData& row : *pending.value)
  {
    const std::optional<std::uint64_t> interkassaId = interkassaIdOf(row);
    if (!interkassaId)
    {
      spdlog::error("[billing] Interkassa withdrawal {}: no data[0].id in its stored answer", std::string(row.uuid().value()));
      continue;
    }
    const boxpp::CreateResult<InterkassaWithdrawalPath> path =
      InterkassaWithdrawalPathValidator::create(InterkassaWithdrawalPath::Fields{.transaction_id = *interkassaId});
    if (!path.model)
    {
      continue;
    }
    const boxpp::ClientResult<InterkassaWithdrawalInfo> info = api->withdrawal(*path.model, settings->api_key(), checkout->id());
    if (!info.data)
    {
      spdlog::error("[billing] Interkassa withdrawal {}: {}", std::string(row.uuid().value()), info.error.value_or(""));
      continue;
    }
    if (!isOk(info.data->status()))
    {
      continue;
    }
    const std::int64_t code = info.data->code().value_or(0);
    // TODO(billing): today a missing code read as 0, a payout made; kept.
    const bool paid    = code == static_cast<std::int64_t>(billing_api::toInt(billing_api::InterkassaWithdrawalCode::Paid));
    const bool waiting = code == static_cast<std::int64_t>(billing_api::toInt(billing_api::InterkassaWithdrawalCode::Pending));
    if (waiting)
    {
      continue;
    }
    const std::optional<Failure> settled = paid ? approvePayout(billing, *api, *settings, *checkout, row)
                                                : declinePayout(billing,
                                                                *api,
                                                                *settings,
                                                                *checkout,
                                                                row,
                                                                billing_api::TransactionType::WithdrawalRequestDeclinedByPaymentProvider,
                                                                "Withdrawal transaction request got declined by InterKassa");
    if (settled)
    {
      spdlog::error("[billing] Interkassa withdrawal {}: {}", std::string(row.uuid().value()), settled->description());
    }
  }
  return std::nullopt;
}

std::optional<Failure> declineExpiredWithdrawals(Billing& billing) noexcept
{
  const std::optional<InterkassaSettings>& settings              = billing.settings().providers().interkassa();
  const std::shared_ptr<billing_api::InterkassaApiApiClient> api = withdrawApiClient(billing);
  if (!settings || !api)
  {
    return internal("InterKassa is not configured");
  }
  const std::optional<InterkassaCheckout> checkout = checkoutFor(*settings, pollerGeo);
  if (!checkout)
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
  const std::chrono::system_clock::time_point to             = std::chrono::floor<std::chrono::days>(now) + std::chrono::days(1);
  const Outcome<std::vector<PaymentTransactionData>> pending = pendingWithdrawals(billing,
                                                                                  *settings,
                                                                                  {
                                                                                    billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider,
                                                                                    billing_api::TransactionType::WithdrawalRequestedByPlayer,
                                                                                    billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider,
                                                                                  });
  if (!pending.ok())
  {
    return *pending.failure;
  }
  for (const PaymentTransactionData& row : *pending.value)
  {
    if (row.created_at() < from || row.created_at() >= to)
    {
      continue;
    }
    // Today's queue builder required Interkassa's id in the row's answer for these too.
    if (!interkassaIdOf(row))
    {
      spdlog::error("[billing] Interkassa withdrawal {}: no data[0].id in its stored answer", std::string(row.uuid().value()));
      continue;
    }
    const std::optional<Failure> declined = declinePayout(billing,
                                                          *api,
                                                          *settings,
                                                          *checkout,
                                                          row,
                                                          billing_api::TransactionType::WithdrawalRequestApprovalPeriodExpired,
                                                          "InterKassa did not approve withdrawal transaction for allowed number of days");
    if (declined)
    {
      spdlog::error("[billing] Interkassa withdrawal {}: {}", std::string(row.uuid().value()), declined->description());
    }
  }
  return std::nullopt;
}

} // namespace billing::providers::interkassa
