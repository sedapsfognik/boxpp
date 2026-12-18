#include "psps/payplace/PayplaceIntegration.hpp"

#include "generated/cpp/enums/PayplaceService.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/psps/PayplaceInvoiceValidator.hpp"
#include "generated/cpp/models/psps/PayplaceSettings.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "psps/payplace/PayplaceCallbackFields.hpp"
#include "psps/payplace/PayplaceCodes.hpp"
#include "psps/payplace/PayplaceDepositWebhook.hpp"
#include "psps/payplace/PayplaceSignature.hpp"
#include "psps/payplace/PayplaceVariants.hpp"
#include "psps/payplace/PayplaceWithdrawalWebhook.hpp"
#include "service/BillingService.hpp"

#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <nlohmann/json.hpp>

#include <string_view>

namespace billing::psps::payplace
{

namespace
{

/// The relationship each callback names its service under.
constexpr std::string_view depositService    = "payment-service";
constexpr std::string_view withdrawalService = "payout-service";

/// The callback's body as JSON. It is read untrusted, only to pick the key (payplace.md N1).
boxpp::ServiceResult<nlohmann::json> getDocument(const boxpp::HttpRequest& request) noexcept
{
  const nlohmann::json document = nlohmann::json::parse(request.body(), nullptr, false);
  if (document.is_discarded())
  {
    // TODO(billing): review — changed from today: a body that isn't JSON threw (500); here it is a 400.
    return boxpp::ServiceResult<nlohmann::json>::ofError(badRequest("Invalid JSON received from Payplace"));
  }

  return boxpp::ServiceResult<nlohmann::json>::of(document);
}

/// The service the body names under `relationship`; std::nullopt when it names none, or an unknown one.
std::optional<billing_api::PayplaceService> getServiceNamed(const nlohmann::json& document, std::string_view relationship) noexcept
{
  const std::optional<std::string> relationshipId = getRelationshipId(document, relationship);
  return relationshipId ? getService(*relationshipId) : std::nullopt;
}

/// The refusal of a service no Payplace provider of that direction has.
boxpp::ServiceError unprocessableService(const nlohmann::json& document, std::string_view relationship) noexcept
{
  return badRequest("Unimplemented or unprocessable Payplace service provided: " + getRelationshipId(document, relationship).value_or(""));
}

/// The x-signature of the raw body checked with `key`.
std::optional<boxpp::ServiceError> getKeyRefusal(std::string_view signature, std::string_view key, const boxpp::HttpRequest& request) noexcept
{
  if (!signatureMatches(signature, key, request.body()))
  {
    return badRequest("Signature check failed");
  }

  return std::nullopt;
}

/// The callback as Payplace's invoice, with its attributes.
boxpp::ServiceResult<PayplaceInvoice> getInvoice(const boxpp::HttpRequest& request) noexcept
{
  const boxpp::CreateResult<PayplaceInvoice> modelOfJson = getModelOfJson<PayplaceInvoice, PayplaceInvoiceValidator>(request.body());
  if (!modelOfJson.model)
  {
    // TODO(billing): today a field of an unexpected type answered 500 or was read as its default; here the callback
    // is refused with the validator's words.
    return boxpp::ServiceResult<PayplaceInvoice>::ofError(badRequest("missing 'data': " + modelOfJson.error.value_or("")));
  }

  if (!modelOfJson.model->data().attributes())
  {
    return boxpp::ServiceResult<PayplaceInvoice>::ofError(badRequest("missing 'attributes' in 'data'"));
  }

  return boxpp::ServiceResult<PayplaceInvoice>::of(*modelOfJson.model);
}

} // namespace

PayplaceIntegration::PayplaceIntegration(BillingService& billing) noexcept : billing_(billing)
{
}

std::optional<boxpp::ServiceError> PayplaceIntegration::checkDepositSignature(const boxpp::HttpRequest& request) const noexcept
{
  const std::optional<std::string_view> signature = request.header("x-signature");
  if (!signature)
  {
    return badRequest("Invalid Payplace header provided - no 'x-signature' is found");
  }

  const boxpp::ServiceResult<nlohmann::json> document = getDocument(request);
  if (!document.ok())
  {
    return document.error;
  }

  const std::optional<billing_api::PspId> depositPsp = getDepositPsp(getServiceNamed(*document.value, depositService));
  if (!depositPsp)
  {
    return unprocessableService(*document.value, depositService);
  }

  const std::optional<PayplaceSettings>& settings = billing_.getSettings().psps().payplace();
  if (!settings)
  {
    return internal("Payplace is not configured (psps.payplace)");
  }

  return getKeyRefusal(*signature, getAccounts(*settings, *depositPsp).payin().private_api_key(), request);
}

std::optional<boxpp::ServiceError> PayplaceIntegration::checkWithdrawalSignature(const boxpp::HttpRequest& request) const noexcept
{
  const std::optional<std::string_view> signature = request.header("x-signature");
  if (!signature)
  {
    return badRequest("Invalid Payplace header provided - no 'x-signature' is found");
  }

  const boxpp::ServiceResult<nlohmann::json> document = getDocument(request);
  if (!document.ok())
  {
    return document.error;
  }

  const std::optional<billing_api::PspId> withdrawalPsp = getWithdrawalPsp(getServiceNamed(*document.value, withdrawalService));
  if (!withdrawalPsp)
  {
    return unprocessableService(*document.value, withdrawalService);
  }

  const std::optional<PayplaceSettings>& settings = billing_.getSettings().psps().payplace();
  if (!settings)
  {
    return internal("Payplace is not configured (psps.payplace)");
  }

  return getKeyRefusal(*signature, getAccounts(*settings, *withdrawalPsp).payout().private_api_key(), request);
}

std::optional<boxpp::ServiceError> PayplaceIntegration::depositWebhook(const boxpp::HttpRequest& request) noexcept
{
  const boxpp::ServiceResult<nlohmann::json> document = getDocument(request);
  if (!document.ok())
  {
    return document.error;
  }

  const std::optional<billing_api::PayplaceService> serviceNamed = getServiceNamed(*document.value, depositService);
  const std::optional<billing_api::PspId> depositPsp             = getDepositPsp(serviceNamed);
  if (!serviceNamed || !depositPsp)
  {
    return unprocessableService(*document.value, depositService);
  }

  const boxpp::ServiceResult<PayplaceInvoice> invoice = getInvoice(request);
  if (!invoice.ok())
  {
    return invoice.error;
  }

  return recordDepositCallback(billing_, *depositPsp, *serviceNamed, *invoice.value, request.body());
}

std::optional<boxpp::ServiceError> PayplaceIntegration::withdrawalWebhook(const boxpp::HttpRequest& request) noexcept
{
  const boxpp::ServiceResult<nlohmann::json> document = getDocument(request);
  if (!document.ok())
  {
    return document.error;
  }

  const std::optional<billing_api::PspId> withdrawalPsp = getWithdrawalPsp(getServiceNamed(*document.value, withdrawalService));
  if (!withdrawalPsp)
  {
    return unprocessableService(*document.value, withdrawalService);
  }

  const boxpp::ServiceResult<PayplaceInvoice> invoice = getInvoice(request);
  if (!invoice.ok())
  {
    return invoice.error;
  }

  return recordPayoutCallback(billing_, *withdrawalPsp, *invoice.value, *document.value, request.body());
}

} // namespace billing::psps::payplace
