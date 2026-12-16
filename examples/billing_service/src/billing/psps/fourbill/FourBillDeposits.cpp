#include "billing/psps/fourbill/FourBillDeposits.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/psps/fourbill/FourBillAmounts.hpp"
#include "billing/psps/fourbill/FourBillRefusals.hpp"
#include "billing/psps/fourbill/FourBillRequests.hpp"
#include "billing/psps/fourbill/FourBillRows.hpp"
#include "billing/psps/fourbill/FourBillWireNames.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/DepositErrorCodeConversions.hpp"
#include "generated/cpp/enums/FourBillTrafficTypeConversions.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/psps/FourBillCreateDepositRequestValidator.hpp"
#include "generated/cpp/models/psps/FourBillCreateDepositResponseValidator.hpp"
#include "generated/cpp/models/psps/FourBillDepositFieldsValidator.hpp"
#include "generated/cpp/models/psps/FourBillPointValidator.hpp"
#include "generated/cpp/models/requests/DepositRequestValidator.hpp"
#include "generated/cpp/types/Url.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::fourbill
{

namespace
{

// Where today's method throws: the core writes DepositLinkGenerationByPaymentProviderFailed with the text and
// answers 500 DepositPreparationFailed (DepositAPI.cpp:512-537).
boxpp::ServiceResult<DepositStarted> thrown(const std::string& text) noexcept
{
  return boxpp::ServiceResult<DepositStarted>::ofError(internal(billing_api::DepositErrorCode::DepositPreparationFailed, text));
}

std::string jsonText(const nlohmann::json& document) noexcept
{
  return document.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// One row after the deposit's DepositRequestedByPlayer row, built by `rowAfter` from it, in its own transaction
// (today's TransactionGuard around each updateBalance).
std::optional<boxpp::ServiceError>
recordAfterRequest(BillingService& billing,
                   const DepositContext& context,
                   const std::function<boxpp::ServiceResult<NewPaymentTransactionData>(const PaymentTransactionData& requested)>& rowAfter) noexcept
{
  return billing.storage().writeStatus(
    [&](BillingTx& tx) -> std::optional<boxpp::ServiceError>
    {
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> requested = tx.rowById(context.requested_row_id());
      if (!requested.ok())
      {
        return boxpp::asServiceError(boxpp::errorOf(requested));
      }

      if (!*requested.value)
      {
        return internal("the deposit's requested row " + std::to_string(context.requested_row_id().value()) + " is gone");
      }

      const boxpp::ServiceResult<NewPaymentTransactionData> row = rowAfter(**requested.value);
      if (!row.ok())
      {
        return row.error;
      }

      const boxpp::ServiceResult<PaymentTransactionData> stored = payments::record(tx, billing.settings(), *row.value);
      return stored.ok() ? std::nullopt : stored.error;
    });
}

// Today's depositCurrencyConversionFail (Pix.cpp:56-91): DepositCurrencyConversionFailed with the funds that
// didn't convert, the player's request and the error text; no balance effect.
std::optional<boxpp::ServiceError> recordConversionFailure(BillingService& billing,
                                                           const DepositContext& context,
                                                           billing_api::MoneyType moneyType,
                                                           billing_api::Currency currency,
                                                           std::int64_t cents,
                                                           const std::string& errorText) noexcept
{
  const std::string sentByPlayer = jsonOf<DepositRequest, DepositRequestValidator>(context.request());
  return recordAfterRequest(billing,
                            context,
                            [&](const PaymentTransactionData& requested)
                            {
                              return nextRow(requested,
                                             billing_api::TransactionType::DepositCurrencyConversionFailed,
                                             moneyType,
                                             currency,
                                             cents,
                                             0,
                                             std::nullopt,
                                             std::nullopt,
                                             sentByPlayer,
                                             errorText);
                            });
}

// The error JSON today's method builds for a failed conversion (Pix.cpp:86-90), as text.
std::string conversionErrorJson(const std::string& errorText) noexcept
{
  const nlohmann::json error = {
    {"code", billing_api::toInt(billing_api::DepositErrorCode::DepositCurrencyConversionFailed)},
    {"description", errorText},
  };
  return jsonText(nlohmann::json{{"error", error}});
}

// Today's hasSuccessfulDeposits (PlayerData.cpp:1089-1099): any DepositWebhookApprovedByPaymentProvider row of
// the player in that money config.
boxpp::ServiceResult<bool>
hasApprovedDeposits(BillingService& billing, const billing_api::PlayerId& player, billing_api::MoneyType moneyType, billing_api::Currency currency) noexcept
{
  return billing.storage().read<bool>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<bool>
    {
      const boxpp::StorageResult<std::vector<PaymentTransactionData>> rows =
        tx.playerRows(player, {billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider}, std::nullopt);
      if (!rows.ok())
      {
        return boxpp::ServiceResult<bool>::ofError(boxpp::errorOf(rows));
      }

      return boxpp::ServiceResult<bool>::of(std::any_of(rows.value->begin(),
                                                        rows.value->end(),
                                                        [&](const PaymentTransactionData& row)
                                                        {
                                                          return row.money_type_id() == moneyType && row.currency_id() == currency;
                                                        }));
    });
}

// Today's validateClientDataBeforeRequest (Pix.cpp:861-869, MP.cpp:932-947): present but empty is refused here.
std::optional<std::string> missingClientData(const DepositRequest& request, bool mercadoPago) noexcept
{
  if (!request.document_id() || request.document_id()->empty())
  {
    return std::string("No tax id provided");
  }

  if (mercadoPago && (!request.first_name() || request.first_name()->empty()))
  {
    return std::string("No first name provided");
  }

  if (mercadoPago && (!request.last_name() || request.last_name()->empty()))
  {
    return std::string("No last name provided");
  }

  return std::nullopt;
}

// Why 4bill didn't create the deposit, in today's words (FourBillPp.cpp:94-108), or nothing when it did.
std::optional<std::string> refusalOf(const boxpp::ClientResult<FourBillCreateDepositResponse>& answer) noexcept
{
  if (!answer.ok() || !answer.data)
  {
    return refusalText(answer.statusCode, answer.error.value_or("no answer"), "");
  }

  if (isRefusal(answer.data->error()))
  {
    return refusalText(answer.statusCode, "OK", answerToWire(jsonOf<FourBillCreateDepositResponse, FourBillCreateDepositResponseValidator>(*answer.data)));
  }

  return std::nullopt;
}

} // namespace

boxpp::ServiceResult<DepositStarted> requestDeposit(BillingService& billing, const FourBillGateway& gateway, const DepositContext& context) noexcept
{
  const DepositRequest& request = context.request();
  const bool mercadoPago        = gateway.method() == billing_api::PspId::FourBillMercadoPago;
  const std::string customerIp  = request.customer_ip() ? std::string(request.customer_ip()->value()) : std::string();
  // TODO(billing): require_real_ip stands for today's ip_data.key != "INVALID_IP_DATA_API_KEY" check, and the
  // code (DepositEmptyXRealIp here, SignUpErrorCode::EmptyXRealIp in the base, bug 11) is lost in the core's
  // 500 DepositPreparationFailed, as today. Today: Pix.cpp:35-38, FourBillPp.cpp:43-46.
  if (customerIp.empty() && billing.settings().require_real_ip())
  {
    return thrown("X-Real-Ip is empty");
  }

  // TODO(billing): a missing document id or name is the player's mistake but answers 500: today's
  // BadRequestException is rethrown and the core turns any throw into 500 DepositPreparationFailed (bug 13);
  // kept. Today: Pix.cpp:40-45, MP.cpp:44-54, 169-172.
  if (!request.document_id())
  {
    return thrown("No document id provided");
  }

  if (mercadoPago && !request.first_name())
  {
    return thrown("No first name provided");
  }

  if (mercadoPago && !request.last_name())
  {
    return thrown("No last name provided");
  }

  const std::optional<billing_api::EmailAddress>& email = context.profile().email();
  if (!email)
  {
    return thrown("failed to generate deposit link since no email found for playerId " + std::to_string(context.profile().player_id().value()));
  }

  const boxpp::StorageResult<std::optional<PspData>> pspRow = billing.storage().psp(gateway.method());
  if (!pspRow.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(boxpp::errorOf(pspRow));
  }

  if (!*pspRow.value)
  {
    return thrown("invalid payment provider currency retrieived from settings");
  }

  const PspData& psp                      = **pspRow.value;
  const billing_api::Currency pspCurrency = psp.currency_id();
  const Funds& requested                  = request.funds();
  const std::int64_t requestedCents       = requested.amount().value();

  const boxpp::ServiceResult<std::int64_t> converted = billing.exchange().fromBaseToPsp(requestedCents, requested.currency_id(), pspCurrency);
  if (!converted.ok())
  {
    const std::string errorText = "to payment currency funds: " + converted.error->message();
    if (const std::optional<boxpp::ServiceError> failed =
          recordConversionFailure(billing, context, requested.money_type_id(), requested.currency_id(), requestedCents, errorText))
    {
      return boxpp::ServiceResult<DepositStarted>::ofError(*failed);
    }

    return boxpp::ServiceResult<DepositStarted>::ofError(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText));
  }

  const std::int64_t fee                  = depositFee(psp, *converted.value);
  const std::optional<std::int64_t> total = depositTotal(*converted.value, fee);
  if (!total)
  {
    return thrown("the deposit's amount with its fee overflows: " + std::to_string(*converted.value) + " + " + std::to_string(fee));
  }

  const boxpp::ServiceResult<std::int64_t> base = billing.exchange().toBase(requestedCents, requested.currency_id());
  if (!base.ok())
  {
    const std::string errorText = "to base currency funds: " + base.error->message();
    if (const std::optional<boxpp::ServiceError> failed =
          recordConversionFailure(billing, context, requested.money_type_id(), requested.currency_id(), requestedCents, errorText))
    {
      return boxpp::ServiceResult<DepositStarted>::ofError(*failed);
    }

    // TODO(billing): today this one writes its row and then throws (Pix.cpp:110-115), so the core writes a
    // second row, DepositLinkGenerationByPaymentProviderFailed, with the error JSON as its text; kept.
    return thrown(conversionErrorJson(errorText));
  }

  const boxpp::ServiceResult<std::int64_t> feeBase = billing.exchange().toBase(fee, pspCurrency);
  if (!feeBase.ok())
  {
    const std::string errorText = "to base currency fee funds: " + feeBase.error->message();
    if (const std::optional<boxpp::ServiceError> failed = recordConversionFailure(billing, context, requested.money_type_id(), pspCurrency, fee, errorText))
    {
      return boxpp::ServiceResult<DepositStarted>::ofError(*failed);
    }

    return boxpp::ServiceResult<DepositStarted>::ofError(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText));
  }

  // TODO(billing): today asks for approved deposits in the provider's currency (BRL, ARS), but approvals are
  // recorded in the base currency, so every deposit is "ftd" (bug 8); kept. Today: Pix.cpp:165, MP.cpp:176.
  const boxpp::ServiceResult<bool> deposited = hasApprovedDeposits(billing, context.profile().player_id(), requested.money_type_id(), pspCurrency);
  if (!deposited.ok())
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*deposited.error);
  }

  const billing_api::FourBillTrafficType trafficType = *deposited.value ? billing_api::FourBillTrafficType::Std : billing_api::FourBillTrafficType::Ftd;

  if (const std::optional<std::string> missing = missingClientData(request, mercadoPago))
  {
    return thrown(*missing);
  }

  const std::optional<FourBillAuth> auth = gateway.auth();
  if (!auth)
  {
    return thrown("FourBill deposit preparation error: no auth hash");
  }

  const FourBillSettings& settings                       = gateway.settings();
  const FourBillMethodSettings& method                   = gateway.methodSettings();
  const std::string uuid                                 = context.transaction_uuid().value();
  const boxpp::CreateResult<FourBillDepositFields> payer = FourBillDepositFieldsValidator::create({
    .traffic_type = trafficType,
    .first_name   = mercadoPago ? request.first_name() : std::nullopt,
    .last_name    = mercadoPago ? request.last_name() : std::nullopt,
    .email        = email->value(),
    .tax_id       = *request.document_id(),
  });
  const boxpp::CreateResult<FourBillPoint> point         = FourBillPointValidator::create({
            .return_url   = std::string(settings.result_url().value()) + uuid,
            .callback_url = withUuid(settings.deposit_webhook_url().value(), uuid),
  });
  if (!payer.model || !point.model)
  {
    return thrown("FourBill deposit preparation error: " + payer.error.value_or("") + point.error.value_or(""));
  }

  const boxpp::CreateResult<FourBillCreateDepositRequest> made = FourBillCreateDepositRequestValidator::create({
    .auth                    = *auth,
    .payer                   = *payer.model,
    .account_id              = settings.account_id(),
    .wallet_id               = method.wallet_id(),
    .service_id              = method.payin_service_id(),
    .amount                  = *total,
    .amount_currency         = billing_api::toStringStd(pspCurrency),
    .locale                  = localeFor(context.profile().language(), settings.available_languages()),
    .external_customer_id    = context.profile().player_id().value(),
    .customer_ip_address     = customerIp,
    .external_transaction_id = context.transaction_uuid(),
    .point                   = *point.model,
  });
  if (!made.model)
  {
    return thrown("FourBill deposit preparation error: " + made.error.value_or(""));
  }

  const std::string sent = requestToWire(jsonOf<FourBillCreateDepositRequest, FourBillCreateDepositRequestValidator>(*made.model));

  const boxpp::ClientResult<FourBillCreateDepositResponse> answer = gateway.createDeposit(made.model->fields());
  if (const std::optional<std::string> refusal = refusalOf(answer))
  {
    // Today the text is the `response` (a JSON string) of an InternalErrorException (FourBillPp.cpp:108-115)
    // that the method turns into this row and a 500 (Pix.cpp:126-160, 173-179). The 500 drops the code, and
    // the core passes a failure without a code on as it is (it wrote no row of its own).
    const std::string received = jsonText(nlohmann::json(*refusal));
    if (const std::optional<boxpp::ServiceError> failed =
          recordAfterRequest(billing,
                             context,
                             [&](const PaymentTransactionData& requestedRow)
                             {
                               return nextRow(requestedRow,
                                              billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed,
                                              requested.money_type_id(),
                                              billing.exchange().baseCurrency(),
                                              *base.value,
                                              *feeBase.value,
                                              std::nullopt,
                                              std::nullopt,
                                              sent,
                                              received);
                             }))
    {
      return boxpp::ServiceResult<DepositStarted>::ofError(*failed);
    }

    return boxpp::ServiceResult<DepositStarted>::ofError(internal("failed to create Fourbill deposit transaction: " + received));
  }

  const std::string received = answerToWire(jsonOf<FourBillCreateDepositResponse, FourBillCreateDepositResponseValidator>(*answer.data));
  const std::optional<FourBillDepositAnswer>& created = answer.data->response();
  const std::optional<FourBillDepositResult> result   = created ? created->result() : std::nullopt;
  if (!result || !result->pay_url())
  {
    // TODO(billing): a 200 without response.result.pay_url fails after 4bill created its transaction, which
    // then has no link row here (bug 14); kept. Today: Pix.cpp:187-191 throws to the core.
    return thrown("FourBill deposit answer has no response.result.pay_url: " + received);
  }

  const std::optional<billing_api::Url> url = billing_api::Url::create(*result->pay_url()).value;
  if (!url)
  {
    return thrown("FourBill deposit answer's pay_url is not a URL: " + *result->pay_url());
  }

  const std::string pspTransactionId = std::to_string(result->id().value_or(0));
  if (const std::optional<boxpp::ServiceError> failed = recordAfterRequest(billing,
                                                                           context,
                                                                           [&](const PaymentTransactionData& requestedRow)
                                                                           {
                                                                             return nextRow(requestedRow,
                                                                                            billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider,
                                                                                            requested.money_type_id(),
                                                                                            pspCurrency,
                                                                                            *converted.value,
                                                                                            fee,
                                                                                            std::nullopt,
                                                                                            pspTransactionId,
                                                                                            sent,
                                                                                            received);
                                                                           }))
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*failed);
  }

  return boxpp::ServiceResult<DepositStarted>::of(expectValid(DepositStartedValidator::create({
                                                                .transaction_uuid = context.transaction_uuid(),
                                                                .url              = *url,
                                                                .transaction_id   = std::nullopt,
                                                              }),
                                                              "DepositStarted"));
}

} // namespace billing::psps::fourbill
