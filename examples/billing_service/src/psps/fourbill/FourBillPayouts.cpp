#include "psps/fourbill/FourBillPayouts.hpp"

#include "billing/events/Events.hpp"
#include "billing/payments/Recorder.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"
#include "generated/cpp/models/PspAnswerValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/psps/FourBillCreatePayoutRequestValidator.hpp"
#include "generated/cpp/models/psps/FourBillCreatePayoutResponseValidator.hpp"
#include "generated/cpp/models/psps/FourBillPointValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "psps/fourbill/FourBillAmounts.hpp"
#include "psps/fourbill/FourBillRefusals.hpp"
#include "psps/fourbill/FourBillRequests.hpp"
#include "psps/fourbill/FourBillRows.hpp"
#include "psps/fourbill/FourBillWireNames.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <string>

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace billing::psps::fourbill
{

namespace
{

std::string getJsonText(const nlohmann::json& document) noexcept
{
  return document.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// TODO(billing): what createWithdrawalTransaction throws outside its try (an empty X-Real-Ip, a card holder
// name without a space) reaches the method's catch (...), which answers this text without a decline row
// and loses the reason (bug 12); kept, the reason logged. The approval rolls back, as today. Today:
// FourBillPp.cpp:129-176, Pix.cpp:338-341, MP.cpp:350-353.
boxpp::ServiceResult<PspAnswer> unknownFailure(const std::string& reason) noexcept
{
  spdlog::error("[billing] FourBill withdrawal creation failed before the call: {}", reason);
  return boxpp::ServiceResult<PspAnswer>::ofError(internal("unknown error occurred during withdrawal creation"));
}

// Why 4bill didn't create the payout, in today's words (FourBillPp.cpp:203-218), or nothing when it did.
std::optional<std::string> getRefusal(const boxpp::ClientResult<FourBillCreatePayoutResponse>& answer) noexcept
{
  if (!answer.ok() || !answer.data)
  {
    return getRefusalText(answer.statusCode, answer.error.value_or("no answer"), "");
  }

  if (isRefusal(answer.data->error()))
  {
    return getRefusalText(answer.statusCode, "OK", getJson<FourBillCreatePayoutResponse, FourBillCreatePayoutResponseValidator>(*answer.data));
  }

  return std::nullopt;
}

} // namespace

boxpp::ServiceResult<PspAnswer> requestPayout(BillingService& billing, const FourBillGateway& gateway, BillingTx& tx, const WithdrawalContext& context) noexcept
{
  const PaymentTransactionData& originalRow = context.originalRow();
  const WithdrawalRequest& request          = context.request();
  const bool isPix                          = gateway.getMethod() == billing_api::PspId::FourBillPix;

  const boxpp::StorageResult<std::optional<PspData>> pspRow = tx.getPsp(gateway.getMethod());
  if (!pspRow.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::errorOf(pspRow));
  }

  if (!*pspRow.value)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      internal(billing_api::DepositErrorCode::FundsInvalidCurrency, "no payment provider currency match for player's withdraw currency"));
  }

  const PspData& psp                     = **pspRow.value;
  const billing_api::Currency currencyId = psp.currencyId();

  const boxpp::ServiceResult<std::int64_t> fromBaseToPsp =
    billing.getExchange().getFromBaseToPsp(originalRow.amount().value(), originalRow.currencyId(), currencyId);

  if (!fromBaseToPsp.ok())
  {
    // TODO(billing): today this writes WithdrawalConversionToPaymentProviderCurrencyFailed (refunding the
    // player) and then throws (Pix.cpp:286-291); the approval's rollback discards both and the manager gets a
    // 500 with the error JSON. Here nothing is written and the same failure rolls the approval back.
    const std::string errorText = "to payment currency funds: " + fromBaseToPsp.error->message();

    const nlohmann::json error = {
      {"code", billing_api::toInt(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed)},
      {"description", errorText},
    };

    return boxpp::ServiceResult<PspAnswer>::ofError(
      internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, getJsonText(nlohmann::json{{"error", error}})));
  }

  const std::int64_t payoutFee                  = getPayoutFee(psp, *fromBaseToPsp.value);
  const std::optional<std::int64_t> payoutTotal = getPayoutTotal(*fromBaseToPsp.value, payoutFee);
  if (!payoutTotal)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal("the payout's amount less its fee overflows"));
  }

  const std::string customerIp = context.customerIp() ? std::string(context.customerIp()->value()) : std::string();
  if (customerIp.empty() && billing.getSettings().requireRealIp())
  {
    return unknownFailure("X-Real-Ip is empty");
  }

  // TODO(billing): a Pix payout sends the document id as the pix key (and so as tax_id, with tax_id_country
  // BRA): today's dispatch passes m_DocumentId for pix, "TODO: better handling"; kept. Today:
  // WithdrawalAPI.cpp:1306. Mercado Pago sends the request's pix (normally none).
  const std::string pixKey = isPix ? request.documentId().value_or("") : request.pix().value_or("");
  const std::string email  = context.profile().email() ? std::string(context.profile().email()->value()) : std::string();

  const boxpp::ServiceResult<FourBillPayoutFields> payoutFields = getPayoutFields(
    pixKey, request.documentId().value_or(""), email, request.phoneNumber().value_or(""), request.cbuCvu().value_or(""), request.cardHolderName().value_or(""));

  if (!payoutFields.ok())
  {
    return unknownFailure(payoutFields.error->message());
  }

  const std::optional<FourBillAuth> auth = gateway.getAuth();
  if (!auth)
  {
    return unknownFailure("no auth hash (OpenSSL)");
  }

  const FourBillSettings& settings             = gateway.getSettings();
  const FourBillMethodSettings& methodSettings = gateway.getMethodSettings();
  const std::string uuid                       = originalRow.uuid().value();

  const boxpp::CreateResult<FourBillPoint> point = FourBillPointValidator::create({
    .returnUrl   = std::nullopt,
    .callbackUrl = withUuid(settings.withdrawalWebhookUrl().value(), uuid),
  });

  if (!point.model)
  {
    return unknownFailure(point.error.value_or("the point is refused"));
  }

  const boxpp::CreateResult<FourBillCreatePayoutRequest> made = FourBillCreatePayoutRequestValidator::create({
    .auth                  = *auth,
    .payer                 = *payoutFields.value,
    .accountId             = settings.accountId(),
    .walletId              = methodSettings.walletId(),
    .serviceId             = methodSettings.payoutServiceId(),
    .locale                = "en", // today's note: the locale doesn't matter, no page is shown for a payout
    .amount                = *payoutTotal,
    .amountCurrency        = billing_api::toStringStd(currencyId),
    .point                 = *point.model,
    .externalCustomerId    = originalRow.playerId().value(),
    .customerIpAddress     = customerIp,
    .externalTransactionId = originalRow.uuid(),
  });

  if (!made.model)
  {
    return unknownFailure(made.error.value_or("the payout request is refused"));
  }

  const std::string sent = requestToWire(getJson<FourBillCreatePayoutRequest, FourBillCreatePayoutRequestValidator>(*made.model));

  const boxpp::ClientResult<FourBillCreatePayoutResponse> answer = gateway.createPayout(made.model->fields());
  if (const std::optional<std::string> refusal = getRefusal(answer))
  {
    // TODO(billing): Pix today writes WithdrawalRequestDeclinedByPaymentProvider (refunding the player), then
    // answers a 500 with this text and the approval's rollback discards the row and the refund
    // (Pix.cpp:285-337, WithdrawalAPI.cpp:1309-1312). Here nothing is written: a 502 (badGateway, the
    // contract for a failed payout) and the same rollback.
    // TODO(billing): review — changed from today: Mercado Pago's method returned its error as a JSON array
    // (["error", ["…"]], MP.cpp:346-348) that the dispatch's contains("error") doesn't see
    // (WithdrawalAPI.cpp:1357), so a refused payout was committed with its decline row and refund, notified to
    // the player as WithdrawalRequestApproveByPp and answered 200 (bug 2): a failed payout reported as a
    // success. Here it is badGateway and the approval rolls back, as for Pix.
    return boxpp::ServiceResult<PspAnswer>::ofError(badGateway("failed to create Fourbill withdrawal transaction: " + getJsonText(nlohmann::json(*refusal))));
  }

  const std::optional<FourBillPayoutAnswer>& response = answer.data->response();
  if (!response)
  {
    // Today response.at("response") throws past the method (Pix.cpp:343): a 500, the approval rolled back.
    return boxpp::ServiceResult<PspAnswer>::ofError(internal("FourBill withdrawal answer has no 'response'"));
  }

  const std::string received         = getJson<FourBillCreatePayoutResponse, FourBillCreatePayoutResponseValidator>(*answer.data);
  const std::string pspTransactionId = std::to_string(response->id().value_or(0));

  const boxpp::ServiceResult<NewPaymentTransactionData> nextRow = getNextRow(context.approvalRow(),
                                                                             billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider,
                                                                             originalRow.moneyTypeId(),
                                                                             currencyId,
                                                                             *fromBaseToPsp.value,
                                                                             payoutFee,
                                                                             originalRow.playerPaymentMethodId(),
                                                                             pspTransactionId,
                                                                             sent,
                                                                             received);

  if (!nextRow.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*nextRow.error);
  }

  // WithdrawalRequestApproveByPp: the row alone, no balance effect (BalanceController.cpp:274-297).
  const boxpp::ServiceResult<PaymentTransactionData> stored = payments::record(tx, billing.getSettings(), *nextRow.value);
  if (!stored.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*stored.error);
  }

  // Today the dispatch notifies after its commit (WithdrawalAPI.cpp:1318-1328); here in the same transaction.
  // TODO(billing): today's notification also carries pix and documentId, which notifyBalanceUpdated drops
  // (BalanceController.cpp:3487-3488); BalanceUpdated has no field for them.
  const BalanceUpdated notification = expectValid(BalanceUpdatedValidator::create({
                                                    .playerId        = originalRow.playerId(),
                                                    .reason          = billing_api::UpdateBalanceReason::WithdrawalRequestApproveByPp,
                                                    .transactionUuid = originalRow.uuid(),
                                                    .pspId           = gateway.getMethod(),
                                                    .delta           = std::nullopt,
                                                    .cardHolderName  = request.cardHolderName(),
                                                    .phoneNumber     = request.phoneNumber(),
                                                    .cryptoWallet    = request.cryptoWallet(),
                                                    .failureReasonId = std::nullopt,
                                                    .resolutionId    = std::nullopt,
                                                    .bonusesUpdated  = false,
                                                  }),
                                                  "BalanceUpdated");

  if (const std::optional<boxpp::ServiceError> evented = events::balanceUpdated(tx, billing.getSettings(), notification))
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*evented);
  }

  return boxpp::ServiceResult<PspAnswer>::of(expectValid(PspAnswerValidator::create({
                                                           .answer = getJsonText(nlohmann::json{{"withdrawal_info", "withdrawal requested succesfully"}}),
                                                         }),
                                                         "PspAnswer"));
}

} // namespace billing::psps::fourbill
