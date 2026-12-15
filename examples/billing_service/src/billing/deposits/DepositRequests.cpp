#include "billing/deposits/DepositRequests.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/deposits/CentsValues.hpp"
#include "billing/deposits/DepositLimitCheck.hpp"
#include "billing/deposits/DepositLimits.hpp"
#include "billing/events/Events.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "generated/cpp/enums/DepositErrorCodeConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "generated/cpp/models/account/LimitCheckAnswerValidator.hpp"
#include "generated/cpp/models/core/DepositContextValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/CheckedAccess.hpp>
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
Outcome<NewPaymentTransactionData> depositRow(const billing_api::PlayerId& player,
                                              const DepositRequest& request,
                                              const boxpp::Uuid& uuid,
                                              billing_api::TransactionType type,
                                              const std::string& kept,
                                              const std::optional<std::string>& response) noexcept
{
  return payments::newRow(NewPaymentTransactionData::Fields{
    .uuid                            = uuid,
    .player_id                       = player,
    .type_id                         = type,
    .money_type_id                   = request.funds().money_type_id(),
    .currency_id                     = request.funds().currency_id(),
    .amount                          = anyCents(request.funds().amount().value()),
    .fee                             = nonNegativeCents(0),
    .country_tax                     = nonNegativeCents(0),
    .resolution_id                   = std::nullopt,
    .psp_id                          = request.psp_id(),
    .player_payment_method_id        = std::nullopt,
    .payment_provider_transaction_id = std::nullopt,
    .request_to_payment_provider     = payments::payload(kept),
    .payment_provider_response       = response ? std::optional<billing_api::ProviderPayload>(payments::payload(*response)) : std::nullopt,
    .commentary                      = std::nullopt,
  });
}

// One status row of the deposit in its own transaction (today's failure rows after the request was committed,
// DA:512-538, 540-573). No balance effect.
std::optional<BillingFailure> recordAlone(Billing& billing, const NewPaymentTransactionData& row) noexcept
{
  return billing.storage().writeStatus(
    [&billing, &row](BillingTx& tx) -> std::optional<BillingFailure>
    {
      return payments::record(tx, billing.settings(), row).failure;
    });
}

// Records a failure row after the request was committed; `answer` is what the request answers either way (a
// row that can't be written is logged: the answer is the provider's failure, as today's).
BillingFailure failedAfterRequest(Billing& billing,
                                  const billing_api::PlayerId& player,
                                  const DepositRequest& request,
                                  const boxpp::Uuid& uuid,
                                  billing_api::TransactionType type,
                                  const std::string& kept,
                                  const std::string& reason,
                                  const BillingFailure& answer) noexcept
{
  const Outcome<NewPaymentTransactionData> row = depositRow(player, request, uuid, type, kept, reason);
  const std::optional<BillingFailure> written  = row.ok() ? recordAlone(billing, *row.value) : row.failure;
  if (written)
  {
    spdlog::error("[billing] deposit {}: can't record its {} row: {}", uuid.value(), billing_api::toStringStd(type), written->description());
  }
  return answer;
}

// Today's three Payplace providers take the player's KYC data instead of the request (DA:448-486).
bool needsKyc(billing_api::PspId provider) noexcept
{
  return provider == billing_api::PspId::PayplaceIban || provider == billing_api::PspId::PayplaceCard || provider == billing_api::PspId::PayplaceAppleGooglePay;
}

// Today's handler notifies the player's apps only for the external providers (DA:188-232); Test, Internal and
// InternalCrypto answer without it.
bool notifiesStart(billing_api::PspId provider) noexcept
{
  return provider != billing_api::PspId::Test && provider != billing_api::PspId::Internal && provider != billing_api::PspId::InternalCrypto;
}

bool isCode(const BillingFailure& failure, billing_api::DepositErrorCode code) noexcept
{
  return failure.code() && *failure.code() == billing_api::toStringStd(code);
}

// Serialises the deposit requests of one player until the request row commits, so two of them can't both pass
// the global limits (today: SELECT player … FOR UPDATE, DA:51-59). TODO(billing): billing has no player row; a
// transaction-scoped advisory lock on the player stands for it.
std::optional<BillingFailure> lockPlayer(BillingTx& tx, const billing_api::PlayerId& player) noexcept
{
  return tx.execute("SELECT pg_advisory_xact_lock(hashtextextended('billing-deposit-" + std::to_string(player.value()) + "', 0))");
}

// The request row, or the limit refusal's row (committed either way, as today, DA:351-391).
Outcome<PaymentTransactionData> recordRequest(Billing& billing,
                                              const billing_api::PlayerId& player,
                                              const DepositRequest& request,
                                              const BillingPlayerProfile& profile,
                                              const std::optional<LimitCheckAnswer>& account,
                                              const boxpp::Uuid& uuid,
                                              const std::string& kept) noexcept
{
  return billing.storage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> Outcome<PaymentTransactionData>
    {
      if (const std::optional<BillingFailure> locked = lockPlayer(tx, player))
      {
        return Outcome<PaymentTransactionData>::fail(*locked);
      }
      // TODO(billing): today's code also refuses a player without a balance in the money config (intending 400
      // LackOfRequestedBalance, but answering 500 without a row, bug B3, DA:326-342). Billing holds no balance;
      // the ledger opens one on the first deposit, so there is no such check here.
      if (account)
      {
        const Outcome<DepositLimitVerdict> verdict =
          checkDepositLimits(tx, billing.settings(), player, request, profile, *account, std::chrono::system_clock::now());
        if (!verdict.ok())
        {
          return Outcome<PaymentTransactionData>::fail(*verdict.failure);
        }
        const Outcome<std::optional<std::string>> refused = refusalText(*verdict.value, request.funds());
        if (!refused.ok())
        {
          return Outcome<PaymentTransactionData>::fail(*refused.failure);
        }
        if (*refused.value)
        {
          const Outcome<NewPaymentTransactionData> row =
            depositRow(player, request, uuid, billing_api::TransactionType::DepositRequestedByPlayerFailed, kept, **refused.value);
          return row.ok() ? payments::record(tx, billing.settings(), *row.value) : Outcome<PaymentTransactionData>::fail(*row.failure);
        }
      }
      const Outcome<NewPaymentTransactionData> row =
        depositRow(player, request, uuid, billing_api::TransactionType::DepositRequestedByPlayer, kept, std::nullopt);
      return row.ok() ? payments::record(tx, billing.settings(), *row.value) : Outcome<PaymentTransactionData>::fail(*row.failure);
    });
}

// account_service's part of the limits (Ludoman, the player's own limits), asked before the transaction: it is
// an HTTP call. Nothing for a bot (is_bot skips every limit, DA:344-381).
Outcome<std::optional<LimitCheckAnswer>>
accountLimits(Billing& billing, const billing_api::PlayerId& player, const DepositRequest& request, bool isBot) noexcept
{
  if (isBot)
  {
    return Outcome<std::optional<LimitCheckAnswer>>::of(std::nullopt);
  }
  const Outcome<LimitCheckAnswer> answered = billing.players().checkLimits({
    .player_id     = player,
    .funds         = request.funds(),
    .is_withdrawal = false,
  });
  if (!answered.ok())
  {
    return Outcome<std::optional<LimitCheckAnswer>>::fail(*answered.failure);
  }
  return Outcome<std::optional<LimitCheckAnswer>>::of(*answered.value);
}

void notifyStarted(Billing& billing, const billing_api::PlayerId& player, const DepositRequest& request, const boxpp::Uuid& uuid) noexcept
{
  const BalanceUpdated event = expectValid(BalanceUpdatedValidator::create(BalanceUpdated::Fields{
                                             .player_id        = player,
                                             .reason           = billing_api::UpdateBalanceReason::DepositLinkGenerationByPp,
                                             .transaction_uuid = uuid,
                                             .psp_id           = request.psp_id(),
                                             .bonuses_updated  = false,
                                           }),
                                           "BalanceUpdated");
  // TODO(billing): today's notification is in memory and can't fail (DA:220-230); here a failed write of the
  // event is logged and the deposit still answers its link.
  const std::optional<BillingFailure> written = billing.storage().writeStatus(
    [&billing, &event](BillingTx& tx) -> std::optional<BillingFailure>
    {
      return events::balanceUpdated(tx, billing.settings(), event);
    });
  if (written)
  {
    spdlog::error("[billing] deposit {}: can't write its BalanceUpdated event: {}", uuid.value(), written->description());
  }
}

} // namespace

Outcome<DepositStarted> requestDeposit(Billing& billing, const billing_api::PlayerId& player, const DepositRequest& request, bool byStaff) noexcept
{
  // TODO(billing): today amount, money type, currency and provider are checked by hand with their own codes
  // (FundsInvalidAmount, ZeroFundsAmount, FundsInvalidMoneyType, FundsInvalidCurrency, InvalidPaymentProviderId,
  // DA:62-93, 318-321); here the request model refuses them first (boxpp's 400, without those codes).
  // TODO(billing): review — changed from today: today any player may send is_bot and skip every limit (bug B7);
  // here only the admin endpoint reads it.
  const bool isBot = byStaff && request.is_bot().value_or(false);
  // TODO(billing): today an unknown player is a 500 ("player not found", DA:51-59); here account_service's 404
  // is a 400.
  const Outcome<BillingPlayerProfile> profile = billing.players().profile(player);
  if (!profile.ok())
  {
    return Outcome<DepositStarted>::fail(*profile.failure);
  }
  const Outcome<std::optional<LimitCheckAnswer>> account = accountLimits(billing, player, request, isBot);
  if (!account.ok())
  {
    return Outcome<DepositStarted>::fail(*account.failure);
  }
  // TODO(billing): today's deposits don't check the provider's row at all: active, archived_at, the per-country and
  // per-player visibility the cashier applies (bug B4); kept, nothing is checked here either.
  const boxpp::Uuid uuid                      = boxpp::generateUuid();
  const std::string kept                      = keptRequest(request);
  const Outcome<PaymentTransactionData> first = recordRequest(billing, player, request, *profile.value, *account.value, uuid, kept);
  if (!first.ok())
  {
    return Outcome<DepositStarted>::fail(*first.failure);
  }
  if (first.value->type_id() == billing_api::TransactionType::DepositRequestedByPlayerFailed)
  {
    const std::string refusal = first.value->payment_provider_response() ? std::string(first.value->payment_provider_response()->value()) : std::string();
    return Outcome<DepositStarted>::fail(badRequest(billing_api::DepositErrorCode::DepositLimitError, refusal));
  }
  const billing_api::PspId provider = request.psp_id();
  if (needsKyc(provider) && !profile.value->kyc())
  {
    // TODO(billing): today this BadRequestException is caught with every provider exception (bug B8): the row
    // below and a 500 DepositPreparationFailed instead of 400 DepositInsufficientData; kept.
    const std::string text = "missing KYC personal data for playerId: " + std::to_string(player.value());
    return Outcome<DepositStarted>::fail(failedAfterRequest(billing,
                                                            player,
                                                            request,
                                                            uuid,
                                                            billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed,
                                                            kept,
                                                            text,
                                                            internal(billing_api::DepositErrorCode::DepositPreparationFailed, text)));
  }
  ProviderIntegration* const integration = billing.integration(provider);
  if (!integration)
  {
    // TODO(billing): today's branch for providers 1-4 builds its error as a JSON array (bug B5, DA:502-509), so its
    // DepositRequestedByPlayerFailed row is never written: the request row stays pending (and counts against the
    // global limits) and the answer is the outer default's 400; kept.
    return Outcome<DepositStarted>::fail(
      badRequest(billing_api::DepositErrorCode::NotSupportedPaymentProvider,
                 "incorrect deposit payment provider id: " + std::to_string(static_cast<std::uint32_t>(billing_api::toInt(provider)))));
  }
  const DepositContext context          = expectValid(DepositContextValidator::create(DepositContext::Fields{
                                                        .request          = request,
                                                        .profile          = *profile.value,
                                                        .transaction_uuid = uuid,
                                                        .requested_row_id = first.value->id(),
                                             }),
                                             "DepositContext");
  const Outcome<DepositStarted> started = integration->requestDeposit(context);
  if (!started.ok())
  {
    const BillingFailure& failure = *started.failure;
    if (isCode(failure, billing_api::DepositErrorCode::DepositPreparationFailed))
    {
      // Where today's provider threw (DA:512-538): the core's failure row with the exception's text.
      return Outcome<DepositStarted>::fail(failedAfterRequest(
        billing, player, request, uuid, billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed, kept, failure.description(), failure));
    }
    // TODO(billing): today a provider answering NotSupportedPaymentProvider got the core's
    // DepositRequestedByPlayerFailed row (DA:540-573; no provider does, and B5 kept providers 1-4 from reaching it);
    // here every failure but DepositPreparationFailed is the provider's, its row written by it.
    return started;
  }
  if (notifiesStart(provider))
  {
    notifyStarted(billing, player, request, uuid);
  }
  return started;
}

} // namespace billing::deposits
