#include "billing/deposits/DepositRequests.hpp"

#include "billing/deposits/CentsValues.hpp"
#include "billing/deposits/DepositLimitCheck.hpp"
#include "billing/deposits/DepositLimits.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "generated/cpp/enums/DepositErrorCodeConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "generated/cpp/models/account/LimitCheckAnswerValidator.hpp"
#include "generated/cpp/models/core/DepositContextValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/events/Events.hpp"
#include "service/BillingService.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/UuidGeneration.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace billing::deposits
{

namespace
{

using json = nlohmann::json;

// The request as the first row keeps it (today: the body verbatim, DA:387). TODO(billing): review — changed from
// today: the card number is kept masked (first 6 + last 4), not in full (bug B26).
std::string keptRequest(const DepositRequest& request) noexcept
{
  const std::string text = jsonOf<DepositRequest, DepositRequestValidator>(request);
  if (!request.card_number())
  {
    return text;
  }

  json parsed = json::parse(text, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_object())
  {
    return text;
  }

  const std::string card = request.card_number()->value();
  const std::string mask = std::string(boxpp::slice(card, 0, 6)) + "+" + std::string(boxpp::slice(card, card.size() >= 4 ? card.size() - 4 : 0));
  parsed["card_number"]  = mask; // safe: parsed is an object
  return parsed.dump(-1, ' ', false, json::error_handler_t::replace);
}

// A status row of the deposit as today's core writes it: the requested funds, the provider, the kept request and
// what went wrong, if anything.
boxpp::ServiceResult<NewPaymentTransactionData> depositRow(const billing_api::PlayerId& player,
                                                           const DepositRequest& request,
                                                           const boxpp::Uuid& uuid,
                                                           billing_api::TransactionType type,
                                                           const std::string& kept,
                                                           const std::optional<std::string>& response) noexcept
{
  return payments::newRow(NewPaymentTransactionData::Fields{
    .uuid                     = uuid,
    .player_id                = player,
    .type_id                  = type,
    .money_type_id            = request.funds().money_type_id(),
    .currency_id              = request.funds().currency_id(),
    .amount                   = anyCents(request.funds().amount().value()),
    .fee                      = nonNegativeCents(0),
    .country_tax              = nonNegativeCents(0),
    .resolution_id            = std::nullopt,
    .psp_id                   = request.psp_id(),
    .player_payment_method_id = std::nullopt,
    .psp_transaction_id       = std::nullopt,
    .request_to_psp           = payments::payload(kept),
    .psp_response             = response ? std::optional<billing_api::PspPayload>(payments::payload(*response)) : std::nullopt,
    .commentary               = std::nullopt,
  });
}

// One status row of the deposit in its own transaction (today's failure rows after the request was committed,
// DA:512-538, 540-573). No balance effect.
std::optional<boxpp::ServiceError> recordAlone(BillingService& billing, const NewPaymentTransactionData& row) noexcept
{
  return billing.storage().writeStatus(
    [&billing, &row](BillingTx& tx) -> std::optional<boxpp::ServiceError>
    {
      return payments::record(tx, billing.settings(), row).error;
    });
}

// Records a failure row after the request was committed; `answer` is what the request answers either way (a
// row that can't be written is logged: the answer is the provider's failure, as today's).
boxpp::ServiceError failedAfterRequest(BillingService& billing,
                                       const billing_api::PlayerId& player,
                                       const DepositRequest& request,
                                       const boxpp::Uuid& uuid,
                                       billing_api::TransactionType type,
                                       const std::string& kept,
                                       const std::string& reason,
                                       const boxpp::ServiceError& answer) noexcept
{
  const boxpp::ServiceResult<NewPaymentTransactionData> row = depositRow(player, request, uuid, type, kept, reason);
  const std::optional<boxpp::ServiceError> written          = row.ok() ? recordAlone(billing, *row.value) : row.error;
  if (written)
  {
    spdlog::error("[billing] deposit {}: can't record its {} row: {}", uuid.value(), billing_api::toStringStd(type), written->message());
  }

  return answer;
}

// Today's three Payplace providers take the player's KYC data instead of the request (DA:448-486).
bool needsKyc(billing_api::PspId psp) noexcept
{
  return psp == billing_api::PspId::PayplaceIban || psp == billing_api::PspId::PayplaceCard || psp == billing_api::PspId::PayplaceAppleGooglePay;
}

// Today's handler notifies the player's apps only for the external providers (DA:188-232); Test, Internal and
// InternalCrypto answer without it.
bool notifiesStart(billing_api::PspId psp) noexcept
{
  return psp != billing_api::PspId::Test && psp != billing_api::PspId::Internal && psp != billing_api::PspId::InternalCrypto;
}

bool isCode(const boxpp::ServiceError& failure, billing_api::DepositErrorCode code) noexcept
{
  return failure.code() && *failure.code() == billing_api::toStringStd(code);
}

// The request row, or the limit refusal's row (committed either way, as today, DA:351-391).
boxpp::ServiceResult<PaymentTransactionData> recordRequest(BillingService& billing,
                                                           const billing_api::PlayerId& player,
                                                           const DepositRequest& request,
                                                           const BillingPlayerProfile& profile,
                                                           const std::optional<LimitCheckAnswer>& account,
                                                           const boxpp::Uuid& uuid,
                                                           const std::string& kept) noexcept
{
  return billing.storage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      if (const boxpp::StorageResult<void> locked = tx.lockPlayerDeposits(player); !locked.ok())
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::asServiceError(boxpp::errorOf(locked)));
      }

      // TODO(billing): today's code also refuses a player without a balance in the money config (intending 400
      // LackOfRequestedBalance, but answering 500 without a row, bug B3, DA:326-342). Billing holds no balance;
      // the ledger opens one on the first deposit, so there is no such check here.
      if (account)
      {
        const boxpp::ServiceResult<DepositLimitVerdict> verdict =
          checkDepositLimits(tx, billing.settings(), player, request, profile, *account, std::chrono::system_clock::now());
        if (!verdict.ok())
        {
          return boxpp::ServiceResult<PaymentTransactionData>::ofError(*verdict.error);
        }

        const boxpp::ServiceResult<std::optional<std::string>> refused = refusalText(*verdict.value, request.funds());
        if (!refused.ok())
        {
          return boxpp::ServiceResult<PaymentTransactionData>::ofError(*refused.error);
        }

        if (*refused.value)
        {
          const boxpp::ServiceResult<NewPaymentTransactionData> row =
            depositRow(player, request, uuid, billing_api::TransactionType::DepositRequestedByPlayerFailed, kept, **refused.value);
          return row.ok() ? payments::record(tx, billing.settings(), *row.value) : boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
        }
      }

      const boxpp::ServiceResult<NewPaymentTransactionData> row =
        depositRow(player, request, uuid, billing_api::TransactionType::DepositRequestedByPlayer, kept, std::nullopt);
      return row.ok() ? payments::record(tx, billing.settings(), *row.value) : boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
    });
}

// account_service's part of the limits (Ludoman, the player's own limits), asked before the transaction: it is
// an HTTP call. Nothing for a bot (is_bot skips every limit, DA:344-381).
boxpp::ServiceResult<std::optional<LimitCheckAnswer>>
accountLimits(BillingService& billing, const billing_api::PlayerId& player, const DepositRequest& request, bool isBot) noexcept
{
  if (isBot)
  {
    return boxpp::ServiceResult<std::optional<LimitCheckAnswer>>::of(std::nullopt);
  }

  const boxpp::ServiceResult<LimitCheckAnswer> answered = billing.players().checkLimits({
    .player_id     = player,
    .funds         = request.funds(),
    .is_withdrawal = false,
  });

  if (!answered.ok())
  {
    return boxpp::ServiceResult<std::optional<LimitCheckAnswer>>::ofError(*answered.error);
  }

  return boxpp::ServiceResult<std::optional<LimitCheckAnswer>>::of(*answered.value);
}

void notifyStarted(BillingService& billing, const billing_api::PlayerId& player, const DepositRequest& request, const boxpp::Uuid& uuid) noexcept
{
  const BalanceUpdated event = expectValid(BalanceUpdatedValidator::create({
                                             .player_id        = player,
                                             .reason           = billing_api::UpdateBalanceReason::DepositLinkGenerationByPp,
                                             .transaction_uuid = uuid,
                                             .psp_id           = request.psp_id(),
                                             .bonuses_updated  = false,
                                           }),
                                           "BalanceUpdated");
  // TODO(billing): today's notification is in memory and can't fail (DA:220-230); here a failed write of the
  // event is logged and the deposit still answers its link.
  const std::optional<boxpp::ServiceError> written = billing.storage().writeStatus(
    [&billing, &event](BillingTx& tx) -> std::optional<boxpp::ServiceError>
    {
      return events::balanceUpdated(tx, billing.settings(), event);
    });

  if (written)
  {
    spdlog::error("[billing] deposit {}: can't write its BalanceUpdated event: {}", uuid.value(), written->message());
  }
}

} // namespace

boxpp::ServiceResult<DepositStarted>
requestDeposit(BillingService& billing, const billing_api::PlayerId& player, const DepositRequest& request, bool byStaff) noexcept
{
  // TODO(billing): today amount, money type, currency and provider are checked by hand with their own codes
  // (FundsInvalidAmount, ZeroFundsAmount, FundsInvalidMoneyType, FundsInvalidCurrency, InvalidPaymentProviderId,
  // DA:62-93, 318-321); here the request model refuses them first (boxpp's 400, without those codes).
  // TODO(billing): review — changed from today: today any player may send is_bot and skip every limit (bug B7);
  // here only the admin endpoint reads it.
  const bool isBot = byStaff && request.is_bot().value_or(false);
  // TODO(billing): today an unknown player is a 500 ("player not found", DA:51-59); here account_service's 404
  // is a 400.
  const boxpp::ServiceResult<BillingPlayerProfile> profile = billing.players().profile(player);
  if (!profile.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*profile.error);
  }

  const boxpp::ServiceResult<std::optional<LimitCheckAnswer>> account = accountLimits(billing, player, request, isBot);
  if (!account.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*account.error);
  }

  // TODO(billing): today's deposits don't check the provider's row at all: active, archived_at, the per-country and
  // per-player visibility the cashier applies (bug B4); kept, nothing is checked here either.
  const boxpp::Uuid uuid                                   = boxpp::generateUuid();
  const std::string kept                                   = keptRequest(request);
  const boxpp::ServiceResult<PaymentTransactionData> first = recordRequest(billing, player, request, *profile.value, *account.value, uuid, kept);
  if (!first.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*first.error);
  }

  if (first.value->type_id() == billing_api::TransactionType::DepositRequestedByPlayerFailed)
  {
    const std::string refusal = first.value->psp_response() ? std::string(first.value->psp_response()->value()) : std::string();
    return boxpp::ServiceResult<DepositStarted>::ofError(badRequest(billing_api::DepositErrorCode::DepositLimitError, refusal));
  }

  const billing_api::PspId psp = request.psp_id();
  if (needsKyc(psp) && !profile.value->kyc())
  {
    // TODO(billing): today this BadRequestException is caught with every provider exception (bug B8): the row
    // below and a 500 DepositPreparationFailed instead of 400 DepositInsufficientData; kept.
    const std::string text = "missing KYC personal data for playerId: " + std::to_string(player.value());
    return boxpp::ServiceResult<DepositStarted>::ofError(failedAfterRequest(billing,
                                                                            player,
                                                                            request,
                                                                            uuid,
                                                                            billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed,
                                                                            kept,
                                                                            text,
                                                                            internal(billing_api::DepositErrorCode::DepositPreparationFailed, text)));
  }

  PspIntegration* const integration = billing.integration(psp);
  if (!integration)
  {
    // TODO(billing): today's branch for providers 1-4 builds its error as a JSON array (bug B5, DA:502-509), so its
    // DepositRequestedByPlayerFailed row is never written: the request row stays pending (and counts against the
    // global limits) and the answer is the outer default's 400; kept.
    return boxpp::ServiceResult<DepositStarted>::ofError(
      badRequest(billing_api::DepositErrorCode::NotSupportedPaymentProvider,
                 "incorrect deposit payment provider id: " + std::to_string(static_cast<std::uint32_t>(billing_api::toInt(psp)))));
  }

  const DepositContext context                       = expectValid(DepositContextValidator::create({
                                                                     .request          = request,
                                                                     .profile          = *profile.value,
                                                                     .transaction_uuid = uuid,
                                                                     .requested_row_id = first.value->id(),
                                             }),
                                             "DepositContext");
  const boxpp::ServiceResult<DepositStarted> started = integration->requestDeposit(context);
  if (!started.ok())
  {
    const boxpp::ServiceError& failure = *started.error;
    if (isCode(failure, billing_api::DepositErrorCode::DepositPreparationFailed))
    {
      // Where today's provider threw (DA:512-538): the core's failure row with the exception's text.
      return boxpp::ServiceResult<DepositStarted>::ofError(failedAfterRequest(
        billing, player, request, uuid, billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed, kept, failure.message(), failure));
    }

    // TODO(billing): today a provider answering NotSupportedPaymentProvider got the core's
    // DepositRequestedByPlayerFailed row (DA:540-573; no provider does, and B5 kept providers 1-4 from reaching it);
    // here every failure but DepositPreparationFailed is the provider's, its row written by it.
    return started;
  }

  if (notifiesStart(psp))
  {
    notifyStarted(billing, player, request, uuid);
  }

  return started;
}

} // namespace billing::deposits
