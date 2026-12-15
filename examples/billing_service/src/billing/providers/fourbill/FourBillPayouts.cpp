#include "billing/providers/fourbill/FourBillPayouts.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/events/Events.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/providers/fourbill/FourBillAmounts.hpp"
#include "billing/providers/fourbill/FourBillRefusals.hpp"
#include "billing/providers/fourbill/FourBillRequests.hpp"
#include "billing/providers/fourbill/FourBillRows.hpp"
#include "billing/providers/fourbill/FourBillWireNames.hpp"
#include "billing/storage/ProviderCatalog.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"
#include "generated/cpp/models/ProviderAnswerValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/providers/FourBillCreatePayoutRequestValidator.hpp"
#include "generated/cpp/models/providers/FourBillCreatePayoutResponseValidator.hpp"
#include "generated/cpp/models/providers/FourBillPointValidator.hpp"

#include <string>

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace billing::providers::fourbill
{

namespace
{

std::string jsonText(const nlohmann::json& document) noexcept
{
  return document.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// TODO(billing): what createWithdrawalTransaction throws outside its try (an empty X-Real-Ip, a card holder
// name without a space) reaches the method's catch (...), which answers this text without a decline row
// and loses the reason (bug 12); kept, the reason logged. The approval rolls back, as today. Today:
// FourBillPp.cpp:129-176, Pix.cpp:338-341, MP.cpp:350-353.
Outcome<ProviderAnswer> unknownFailure(const std::string& reason) noexcept
{
  spdlog::error("[billing] FourBill withdrawal creation failed before the call: {}", reason);
  return Outcome<ProviderAnswer>::fail(internal("unknown error occurred during withdrawal creation"));
}

// Why 4bill didn't create the payout, in today's words (FourBillPp.cpp:203-218), or nothing when it did.
std::optional<std::string> refusalOf(const boxpp::ClientResult<FourBillCreatePayoutResponse>& answer) noexcept
{
  if (!answer.ok() || !answer.data)
  {
    return refusalText(answer.statusCode, answer.error.value_or("no answer"), "");
  }
  if (isRefusal(answer.data->error()))
  {
    return refusalText(answer.statusCode, "OK", jsonOf<FourBillCreatePayoutResponse, FourBillCreatePayoutResponseValidator>(*answer.data));
  }
  return std::nullopt;
}

} // namespace

Outcome<ProviderAnswer> requestPayout(Billing& billing, const FourBillGateway& gateway, BillingTx& tx, const WithdrawalContext& context) noexcept
{
  const PaymentTransactionData& original = context.original_row();
  const WithdrawalRequest& request       = context.request();
  const bool isPix                       = gateway.method() == billing_api::PspId::FourBillPix;

  const Outcome<std::optional<PaymentProviderData>> providerRow = storage::provider(tx, gateway.method());
  if (!providerRow.ok())
  {
    return Outcome<ProviderAnswer>::fail(*providerRow.failure);
  }
  if (!*providerRow.value)
  {
    return Outcome<ProviderAnswer>::fail(
      internal(billing_api::DepositErrorCode::FundsInvalidCurrency, "no payment provider currency match for player's withdraw currency"));
  }
  const PaymentProviderData& provider          = **providerRow.value;
  const billing_api::Currency providerCurrency = provider.currency_id();

  const Outcome<std::int64_t> converted = billing.exchange().fromBaseToProvider(original.amount().value(), original.currency_id(), providerCurrency);
  if (!converted.ok())
  {
    // TODO(billing): today this writes WithdrawalConversionToPaymentProviderCurrencyFailed (refunding the
    // player) and then throws (Pix.cpp:286-291); the approval's rollback discards both and the manager gets a
    // 500 with the error JSON. Here nothing is written and the same failure rolls the approval back.
    const std::string errorText = "to payment currency funds: " + converted.failure->description();
    const nlohmann::json error  = {
      {"code", billing_api::toInt(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed)},
      {"description", errorText},
    };
    return Outcome<ProviderAnswer>::fail(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, jsonText(nlohmann::json{{"error", error}})));
  }
  const std::int64_t fee                  = payoutFee(provider, *converted.value);
  const std::optional<std::int64_t> total = payoutTotal(*converted.value, fee);
  if (!total)
  {
    return Outcome<ProviderAnswer>::fail(internal("the payout's amount less its fee overflows"));
  }

  const std::string customerIp = context.customer_ip() ? std::string(context.customer_ip()->value()) : std::string();
  if (customerIp.empty() && billing.settings().require_real_ip())
  {
    return unknownFailure("X-Real-Ip is empty");
  }
  // TODO(billing): a Pix payout sends the document id as the pix key (and so as tax_id, with tax_id_country
  // BRA): today's dispatch passes m_DocumentId for pix, "TODO: better handling"; kept. Today:
  // WithdrawalAPI.cpp:1306. Mercado Pago sends the request's pix (normally none).
  const std::string pixKey                  = isPix ? request.document_id().value_or("") : request.pix().value_or("");
  const std::string email                   = context.profile().email() ? std::string(context.profile().email()->value()) : std::string();
  const Outcome<FourBillPayoutFields> payer = payoutFields(pixKey,
                                                           request.document_id().value_or(""),
                                                           email,
                                                           request.phone_number().value_or(""),
                                                           request.cbu_cvu().value_or(""),
                                                           request.card_holder_name().value_or(""));
  if (!payer.ok())
  {
    return unknownFailure(payer.failure->description());
  }
  const std::optional<FourBillAuth> auth = gateway.auth();
  if (!auth)
  {
    return unknownFailure("no auth hash (OpenSSL)");
  }
  const FourBillSettings& settings               = gateway.settings();
  const FourBillMethodSettings& method           = gateway.methodSettings();
  const std::string uuid                         = original.uuid().value();
  const boxpp::CreateResult<FourBillPoint> point = FourBillPointValidator::create(FourBillPoint::Fields{
    .return_url   = std::nullopt,
    .callback_url = withUuid(settings.withdrawal_webhook_url().value(), uuid),
  });
  if (!point.model)
  {
    return unknownFailure(point.error.value_or("the point is refused"));
  }
  const boxpp::CreateResult<FourBillCreatePayoutRequest> made = FourBillCreatePayoutRequestValidator::create(FourBillCreatePayoutRequest::Fields{
    .auth                    = *auth,
    .payer                   = *payer.value,
    .account_id              = settings.account_id(),
    .wallet_id               = method.wallet_id(),
    .service_id              = method.payout_service_id(),
    .locale                  = "en", // today's note: the locale doesn't matter, no page is shown for a payout
    .amount                  = *total,
    .amount_currency         = billing_api::toStringStd(providerCurrency),
    .point                   = *point.model,
    .external_customer_id    = original.player_id().value(),
    .customer_ip_address     = customerIp,
    .external_transaction_id = original.uuid(),
  });
  if (!made.model)
  {
    return unknownFailure(made.error.value_or("the payout request is refused"));
  }
  const std::string sent = requestToWire(jsonOf<FourBillCreatePayoutRequest, FourBillCreatePayoutRequestValidator>(*made.model));

  const boxpp::ClientResult<FourBillCreatePayoutResponse> answer = gateway.createPayout(made.model->fields());
  if (const std::optional<std::string> refusal = refusalOf(answer))
  {
    // TODO(billing): Pix today writes WithdrawalRequestDeclinedByPaymentProvider (refunding the player), then
    // answers a 500 with this text and the approval's rollback discards the row and the refund
    // (Pix.cpp:285-337, WithdrawalAPI.cpp:1309-1312). Here nothing is written: a 502 (providerFailed, the
    // contract for a failed payout) and the same rollback.
    // TODO(billing): review — changed from today: Mercado Pago's method returned its error as a JSON array
    // (["error", ["…"]], MP.cpp:346-348) that the dispatch's contains("error") doesn't see
    // (WithdrawalAPI.cpp:1357), so a refused payout was committed with its decline row and refund, notified to
    // the player as WithdrawalRequestApproveByPp and answered 200 (bug 2): a failed payout reported as a
    // success. Here it is providerFailed and the approval rolls back, as for Pix.
    return Outcome<ProviderAnswer>::fail(providerFailed("failed to create Fourbill withdrawal transaction: " + jsonText(nlohmann::json(*refusal))));
  }
  const std::optional<FourBillPayoutAnswer>& created = answer.data->response();
  if (!created)
  {
    // Today response.at("response") throws past the method (Pix.cpp:343): a 500, the approval rolled back.
    return Outcome<ProviderAnswer>::fail(internal("FourBill withdrawal answer has no 'response'"));
  }
  const std::string received              = jsonOf<FourBillCreatePayoutResponse, FourBillCreatePayoutResponseValidator>(*answer.data);
  const std::string providerTransactionId = std::to_string(created->id().value_or(0));

  const Outcome<NewPaymentTransactionData> row = nextRow(context.approval_row(),
                                                         billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider,
                                                         original.money_type_id(),
                                                         providerCurrency,
                                                         *converted.value,
                                                         fee,
                                                         original.player_payment_method_id(),
                                                         providerTransactionId,
                                                         sent,
                                                         received);
  if (!row.ok())
  {
    return Outcome<ProviderAnswer>::fail(*row.failure);
  }
  // WithdrawalRequestApproveByPp: the row alone, no balance effect (BalanceController.cpp:274-297).
  const Outcome<PaymentTransactionData> stored = payments::record(tx, billing.settings(), *row.value);
  if (!stored.ok())
  {
    return Outcome<ProviderAnswer>::fail(*stored.failure);
  }
  // Today the dispatch notifies after its commit (WithdrawalAPI.cpp:1318-1328); here in the same transaction.
  // TODO(billing): today's notification also carries pix and documentId, which notifyBalanceUpdated drops
  // (BalanceController.cpp:3487-3488); BalanceUpdated has no field for them.
  const BalanceUpdated notification = expectValid(BalanceUpdatedValidator::create(BalanceUpdated::Fields{
                                                    .player_id         = original.player_id(),
                                                    .reason            = billing_api::UpdateBalanceReason::WithdrawalRequestApproveByPp,
                                                    .transaction_uuid  = original.uuid(),
                                                    .psp_id            = gateway.method(),
                                                    .delta             = std::nullopt,
                                                    .card_holder_name  = request.card_holder_name(),
                                                    .phone_number      = request.phone_number(),
                                                    .crypto_wallet     = request.crypto_wallet(),
                                                    .failure_reason_id = std::nullopt,
                                                    .resolution_id     = std::nullopt,
                                                    .bonuses_updated   = false,
                                                  }),
                                                  "BalanceUpdated");
  if (const std::optional<BillingFailure> evented = events::balanceUpdated(tx, billing.settings(), notification))
  {
    return Outcome<ProviderAnswer>::fail(*evented);
  }
  return Outcome<ProviderAnswer>::of(expectValid(ProviderAnswerValidator::create(ProviderAnswer::Fields{
                                                   .answer = jsonText(nlohmann::json{{"withdrawal_info", "withdrawal requested succesfully"}}),
                                                 }),
                                                 "ProviderAnswer"));
}

} // namespace billing::providers::fourbill
