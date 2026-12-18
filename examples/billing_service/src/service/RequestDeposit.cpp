#include "billing/events/Events.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/players/PlayerDirectory.hpp"
#include "generated/cpp/enums/DepositErrorCodeConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "generated/cpp/models/MoneyConfigValidator.hpp"
#include "generated/cpp/models/account/LimitCheckAnswerValidator.hpp"
#include "generated/cpp/models/core/DepositContextValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/deposits/CentsValues.hpp"
#include "logic/deposits/DepositLimits.hpp"
#include "logic/deposits/GlobalLimitUsage.hpp"
#include "logic/payments/Rows.hpp"
#include "logic/transactions/TransactionTypeSets.hpp"
#include "psps/PspIntegration.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"
#include "storage/BillingTx.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/UuidGeneration.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

// Today's POST /public/deposit (requestDeposit + requestDepositImpl, DA:174-576; docs/source-notes/
// 00-core-deposit-flow.md §1.2), and staff's for a player (the admin endpoint: only there is `is_bot` read):
// checks the limits (unless a staff request says is_bot), commits the DepositRequestedByPlayer row (or, refused,
// DepositRequestedByPlayerFailed and 400 DepositLimitError), dispatches to the provider's integration and tells the
// player's apps their balance changed (BalanceUpdated, DepositLinkGenerationByPp) when an external provider
// started the deposit. A refusal answers 400, a database or a service that failed 503.

boxpp::ServiceResult<DepositStarted> BillingService::requestDeposit(const billing_api::PlayerId& player, const DepositRequest& request) noexcept
{
  // TODO(billing): review — changed from today: today any player may send is_bot and skip every limit (bug B7);
  // here only the admin endpoint reads it.
  return answered(startDeposit(player, request, false), as400Or503);
}

boxpp::ServiceResult<DepositStarted> BillingService::requestDepositByStaff(const billing_api::PlayerId& player, const DepositRequest& request) noexcept
{
  return answered(startDeposit(player, request, request.is_bot().value_or(false)), as400Or503);
}

boxpp::ServiceResult<DepositStarted> BillingService::startDeposit(const billing_api::PlayerId& player, const DepositRequest& request, const bool isBot) noexcept
{
  // TODO(billing): today amount, money type, currency and provider are checked by hand with their own codes
  // (FundsInvalidAmount, ZeroFundsAmount, FundsInvalidMoneyType, FundsInvalidCurrency, InvalidPaymentProviderId,
  // DA:62-93, 318-321); here the request model refuses them first (boxpp's 400, without those codes).
  // TODO(billing): today an unknown player is a 500 ("player not found", DA:51-59); here account_service's 404
  // is a 400.
  const boxpp::ServiceResult<BillingPlayerProfile> profile = getPlayers().getProfile(player);
  if (!profile.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*profile.error);
  }

  const boxpp::ServiceResult<std::optional<LimitCheckAnswer>> accountDepositLimits = getAccountDepositLimits(getPlayers(), player, request, isBot);
  if (!accountDepositLimits.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*accountDepositLimits.error);
  }

  // TODO(billing): today's deposits don't check the provider's row at all: active, archived_at, the per-country and
  // per-player visibility the cashier applies (bug B4); kept, nothing is checked here either.
  const boxpp::Uuid uuid        = boxpp::generateUuid();
  const std::string keptRequest = getKeptRequest(request);

  const boxpp::ServiceResult<PaymentTransactionData> first =
    recordDepositRequest(getStorage(), getSettings(), player, request, *profile.value, *accountDepositLimits.value, uuid, keptRequest);

  if (!first.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*first.error);
  }

  if (first.value->type_id() == billing_api::TransactionType::DepositRequestedByPlayerFailed)
  {
    const std::string refusal = first.value->psp_response() ? std::string(first.value->psp_response()->value()) : std::string();
    return boxpp::ServiceResult<DepositStarted>::ofError(billing::badRequest(billing_api::DepositErrorCode::DepositLimitError, refusal));
  }

  const billing_api::PspId psp = request.psp_id();
  if (needsKyc(psp) && !profile.value->kyc())
  {
    // TODO(billing): today this BadRequestException is caught with every provider exception (bug B8): the row
    // below and a 500 DepositPreparationFailed instead of 400 DepositInsufficientData; kept.
    const std::string text                     = "missing KYC personal data for playerId: " + std::to_string(player.value());
    const billing_api::TransactionType failure = billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed;
    return boxpp::ServiceResult<DepositStarted>::ofError(
      depositFailedAfterRequest(getStorage(),
                                getSettings(),
                                getDepositRowOf(player, request, uuid, failure, keptRequest, text),
                                uuid,
                                failure,
                                billing::internal(billing_api::DepositErrorCode::DepositPreparationFailed, text)));
  }

  billing::PspIntegration* const integration = getIntegration(psp);
  if (!integration)
  {
    // TODO(billing): today's branch for providers 1-4 builds its error as a JSON array (bug B5, DA:502-509), so its
    // DepositRequestedByPlayerFailed row is never written: the request row stays pending (and counts against the
    // global limits) and the answer is the outer default's 400; kept.
    return boxpp::ServiceResult<DepositStarted>::ofError(
      billing::badRequest(billing_api::DepositErrorCode::NotSupportedPaymentProvider,
                          "incorrect deposit payment provider id: " + std::to_string(static_cast<std::uint32_t>(billing_api::toInt(psp)))));
  }

  const DepositContext context = billing::expectValid(DepositContextValidator::create({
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
    if (hasDepositErrorCode(failure, billing_api::DepositErrorCode::DepositPreparationFailed))
    {
      // Where today's provider threw (DA:512-538): the core's failure row with the exception's text.
      const billing_api::TransactionType failed = billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed;
      return boxpp::ServiceResult<DepositStarted>::ofError(depositFailedAfterRequest(
        getStorage(), getSettings(), getDepositRowOf(player, request, uuid, failed, keptRequest, failure.message()), uuid, failed, failure));
    }

    // TODO(billing): today a provider answering NotSupportedPaymentProvider got the core's
    // DepositRequestedByPlayerFailed row (DA:540-573; no provider does, and B5 kept providers 1-4 from reaching it);
    // here every failure but DepositPreparationFailed is the provider's, its row written by it.
    return started;
  }

  if (notifiesStart(psp))
  {
    notifyDepositStarted(getStorage(), getSettings(), player, request, uuid);
  }

  return started;
}

// The request as the first row keeps it (today: the body verbatim, DA:387). TODO(billing): review — changed from
// today: the card number is kept masked (first 6 + last 4), not in full (bug B26).
std::string BillingService::getKeptRequest(const DepositRequest& request) noexcept
{
  const std::string text = billing::getJson<DepositRequest, DepositRequestValidator>(request);
  if (!request.card_number())
  {
    return text;
  }

  nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_object())
  {
    return text;
  }

  const std::string card = request.card_number()->value();
  const std::string mask = std::string(boxpp::slice(card, 0, 6)) + "+" + std::string(boxpp::slice(card, card.size() >= 4 ? card.size() - 4 : 0));
  parsed["card_number"]  = mask; // safe: parsed is an object
  return parsed.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// A status row of the deposit as today's core writes it: the requested funds, the provider, the kept request and
// what went wrong, if anything.
boxpp::ServiceResult<NewPaymentTransactionData> BillingService::getDepositRowOf(const billing_api::PlayerId& player,
                                                                                const DepositRequest& request,
                                                                                const boxpp::Uuid& uuid,
                                                                                const billing_api::TransactionType type,
                                                                                const std::string& kept,
                                                                                const std::optional<std::string>& response) noexcept
{
  return billing::payments::getNewRow({
    .uuid                     = uuid,
    .player_id                = player,
    .type_id                  = type,
    .money_type_id            = request.funds().money_type_id(),
    .currency_id              = request.funds().currency_id(),
    .amount                   = billing::deposits::getAnyCents(request.funds().amount().value()),
    .fee                      = billing::deposits::getNonNegativeCents(0),
    .country_tax              = billing::deposits::getNonNegativeCents(0),
    .resolution_id            = std::nullopt,
    .psp_id                   = request.psp_id(),
    .player_payment_method_id = std::nullopt,
    .psp_transaction_id       = std::nullopt,
    .request_to_psp           = billing::payments::getPayload(kept),
    .psp_response             = response ? std::optional<billing_api::PspPayload>(billing::payments::getPayload(*response)) : std::nullopt,
    .commentary               = std::nullopt,
  });
}

bool BillingService::needsKyc(const billing_api::PspId psp) noexcept
{
  // Today's three Payplace providers take the player's KYC data instead of the request (DA:448-486).
  return psp == billing_api::PspId::PayplaceIban || psp == billing_api::PspId::PayplaceCard || psp == billing_api::PspId::PayplaceAppleGooglePay;
}

bool BillingService::notifiesStart(const billing_api::PspId psp) noexcept
{
  // Today's handler notifies the player's apps only for the external providers (DA:188-232); Test, Internal and
  // InternalCrypto answer without it.
  return psp != billing_api::PspId::Test && psp != billing_api::PspId::Internal && psp != billing_api::PspId::InternalCrypto;
}

DepositLimitVerdict BillingService::getDepositLimitVerdict(const BillingSettings& settings,
                                                           const DepositRequest& request,
                                                           const BillingPlayerProfile& profile,
                                                           const LimitCheckAnswer& account,
                                                           const std::optional<PspHintsData>& hints,
                                                           const std::vector<PaymentTransactionData>& depositRows,
                                                           const std::chrono::system_clock::time_point now) noexcept
{
  const Funds& requested = request.funds();

  const MoneyConfig moneyConfig = billing::expectValid(MoneyConfigValidator::create({
                                                         .money_type_id = requested.money_type_id(),
                                                         .currency_id   = requested.currency_id(),
                                                       }),
                                                       "MoneyConfig");

  const GlobalLimitUsageData daily =
    billing::deposits::getGlobalLimitUsage(depositRows, moneyConfig, now - billing::deposits::getWindowLength(billing_api::GlobalLimitWindow::Daily));

  const GlobalLimitUsageData weekly =
    billing::deposits::getGlobalLimitUsage(depositRows, moneyConfig, now - billing::deposits::getWindowLength(billing_api::GlobalLimitWindow::Weekly));

  const GlobalLimitUsageData monthly =
    billing::deposits::getGlobalLimitUsage(depositRows, moneyConfig, now - billing::deposits::getWindowLength(billing_api::GlobalLimitWindow::Monthly));

  const std::int64_t amount = requested.amount().value();
  return billing::deposits::decideDepositLimits(amount,
                                                billing::deposits::getAccountLimit(account),
                                                billing::deposits::getTrafficMinimumLimit(profile.min_deposit(), requested),
                                                billing::deposits::getPspLimit(hints, amount),
                                                billing::deposits::getGlobalDepositLimit(settings.global_deposit_limits(), daily, weekly, monthly, amount));
}

bool BillingService::hasDepositErrorCode(const boxpp::ServiceError& failure, const billing_api::DepositErrorCode code) noexcept
{
  return failure.code() && *failure.code() == billing_api::toStringStd(code);
}

std::optional<boxpp::ServiceError>
BillingService::recordDepositRowAlone(const billing::BillingStorage& storage, const BillingSettings& settings, const NewPaymentTransactionData& row) noexcept
{
  return storage.writeStatus(
    [&settings, &row](billing::BillingTx& tx) -> std::optional<boxpp::ServiceError>
    {
      return billing::payments::record(tx, settings, row).error;
    });
}

boxpp::ServiceError BillingService::depositFailedAfterRequest(const billing::BillingStorage& storage,
                                                              const BillingSettings& settings,
                                                              const boxpp::ServiceResult<NewPaymentTransactionData>& row,
                                                              const boxpp::Uuid& uuid,
                                                              const billing_api::TransactionType type,
                                                              const boxpp::ServiceError& answer) noexcept
{
  const std::optional<boxpp::ServiceError> written = row.ok() ? recordDepositRowAlone(storage, settings, *row.value) : row.error;
  if (written)
  {
    spdlog::error("[billing] deposit {}: can't record its {} row: {}", uuid.value(), billing_api::toStringStd(type), written->message());
  }

  return answer;
}

boxpp::ServiceResult<DepositLimitVerdict> BillingService::getDepositLimitVerdictIn(billing::BillingTx& tx,
                                                                                   const BillingSettings& settings,
                                                                                   const billing_api::PlayerId& player,
                                                                                   const DepositRequest& request,
                                                                                   const BillingPlayerProfile& profile,
                                                                                   const LimitCheckAnswer& account,
                                                                                   const std::chrono::system_clock::time_point now) noexcept
{
  const Funds& requested                                        = request.funds();
  const boxpp::StorageResult<std::optional<PspHintsData>> hints = tx.getHints(request.psp_id(), requested.currency_id());
  if (!hints.ok())
  {
    return boxpp::ServiceResult<DepositLimitVerdict>::ofError(boxpp::asServiceError(boxpp::errorOf(hints)));
  }

  // TODO(billing): today two SUM queries (BS:252-285); here the player's deposit rows are read and summed.
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> playerRows = tx.getPlayerRows(player, billing::transactions::getDepositTypes(), std::nullopt);
  if (!playerRows.ok())
  {
    return boxpp::ServiceResult<DepositLimitVerdict>::ofError(boxpp::asServiceError(boxpp::errorOf(playerRows)));
  }

  return boxpp::ServiceResult<DepositLimitVerdict>::of(
    BillingService::getDepositLimitVerdict(settings, request, profile, account, *hints.value, *playerRows.value, now));
}

boxpp::ServiceResult<PaymentTransactionData> BillingService::recordDepositRequest(const billing::BillingStorage& storage,
                                                                                  const BillingSettings& settings,
                                                                                  const billing_api::PlayerId& player,
                                                                                  const DepositRequest& request,
                                                                                  const BillingPlayerProfile& profile,
                                                                                  const std::optional<LimitCheckAnswer>& account,
                                                                                  const boxpp::Uuid& uuid,
                                                                                  const std::string& kept) noexcept
{
  return storage.write<PaymentTransactionData>(
    [&](billing::BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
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
          getDepositLimitVerdictIn(tx, settings, player, request, profile, *account, std::chrono::system_clock::now());

        if (!verdict.ok())
        {
          return boxpp::ServiceResult<PaymentTransactionData>::ofError(*verdict.error);
        }

        const boxpp::ServiceResult<std::optional<std::string>> refused = billing::deposits::getRefusalText(*verdict.value, request.funds());
        if (!refused.ok())
        {
          return boxpp::ServiceResult<PaymentTransactionData>::ofError(*refused.error);
        }

        if (*refused.value)
        {
          const boxpp::ServiceResult<NewPaymentTransactionData> row =
            BillingService::getDepositRowOf(player, request, uuid, billing_api::TransactionType::DepositRequestedByPlayerFailed, kept, **refused.value);

          return row.ok() ? billing::payments::record(tx, settings, *row.value) : boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
        }
      }

      const boxpp::ServiceResult<NewPaymentTransactionData> row =
        BillingService::getDepositRowOf(player, request, uuid, billing_api::TransactionType::DepositRequestedByPlayer, kept, std::nullopt);

      return row.ok() ? billing::payments::record(tx, settings, *row.value) : boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
    });
}

boxpp::ServiceResult<std::optional<LimitCheckAnswer>> BillingService::getAccountDepositLimits(const billing::PlayerDirectory& players,
                                                                                              const billing_api::PlayerId& player,
                                                                                              const DepositRequest& request,
                                                                                              const bool isBot) noexcept
{
  if (isBot)
  {
    return boxpp::ServiceResult<std::optional<LimitCheckAnswer>>::of(std::nullopt);
  }

  const boxpp::ServiceResult<LimitCheckAnswer> answered = players.checkLimits({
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

void BillingService::notifyDepositStarted(const billing::BillingStorage& storage,
                                          const BillingSettings& settings,
                                          const billing_api::PlayerId& player,
                                          const DepositRequest& request,
                                          const boxpp::Uuid& uuid) noexcept
{
  const BalanceUpdated event = billing::expectValid(BalanceUpdatedValidator::create({
                                                      .player_id        = player,
                                                      .reason           = billing_api::UpdateBalanceReason::DepositLinkGenerationByPp,
                                                      .transaction_uuid = uuid,
                                                      .psp_id           = request.psp_id(),
                                                      .bonuses_updated  = false,
                                                    }),
                                                    "BalanceUpdated");

  // TODO(billing): today's notification is in memory and can't fail (DA:220-230); here a failed write of the
  // event is logged and the deposit still answers its link.
  const std::optional<boxpp::ServiceError> written = storage.writeStatus(
    [&settings, &event](billing::BillingTx& tx) -> std::optional<boxpp::ServiceError>
    {
      return billing::events::balanceUpdated(tx, settings, event);
    });

  if (written)
  {
    spdlog::error("[billing] deposit {}: can't write its BalanceUpdated event: {}", uuid.value(), written->message());
  }
}
