#include "billing/providers/fourbill/FourBillGateway.hpp"

#include "billing/providers/fourbill/FourBillAuthentication.hpp"
#include "billing/providers/fourbill/FourBillRefusals.hpp"
#include "billing/providers/fourbill/FourBillTransport.hpp"
#include "generated/cpp/clients/FourBillApiApiClient.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"

#include <chrono>
#include <utility>

#include <spdlog/spdlog.h>

namespace billing::providers::fourbill
{

namespace
{

std::shared_ptr<billing_api::FourBillApiApiClient> clientOf(const std::shared_ptr<boxpp::HttpTransport>& shared, const FourBillSettings& settings) noexcept
{
  return std::make_shared<billing_api::FourBillApiApiClient>(std::make_shared<FourBillTransport>(shared),
                                                             billing_api::FourBillApiApiClient::JwtProvider{},
                                                             "",
                                                             std::string(settings.base_url().value()),
                                                             settings.timeout());
}

} // namespace

FourBillGateway::FourBillGateway(const std::shared_ptr<boxpp::HttpTransport>& shared, FourBillSettings settings, billing_api::PspId method) noexcept
  : settings_(std::move(settings))
  , method_(method)
  , client_(clientOf(shared, settings_))
{
}

billing_api::PspId FourBillGateway::method() const noexcept
{
  return method_;
}

const FourBillSettings& FourBillGateway::settings() const noexcept
{
  return settings_;
}

const FourBillMethodSettings& FourBillGateway::methodSettings() const noexcept
{
  return method_ == billing_api::PspId::FourBillMercadoPago ? settings_.mercado_pago() : settings_.pix();
}

std::optional<FourBillAuth> FourBillGateway::auth() const noexcept
{
  return authOf(methodSettings(), sessionKey());
}

boxpp::ClientResult<FourBillCreateDepositResponse> FourBillGateway::createDeposit(const FourBillCreateDepositRequest::Fields& request) const noexcept
{
  return client_->createDeposit(request);
}

boxpp::ClientResult<FourBillCreatePayoutResponse> FourBillGateway::createPayout(const FourBillCreatePayoutRequest::Fields& request) const noexcept
{
  return client_->createPayout(request);
}

std::optional<FourBillFindResponse> FourBillGateway::findTransaction(const boxpp::Uuid& transactionUuid) const noexcept
{
  const std::optional<FourBillAuth> authObject = auth();
  if (!authObject)
  {
    spdlog::error("[billing] FourBill transaction finding error - no auth hash (OpenSSL), uuid: {}", transactionUuid.value());
    return std::nullopt;
  }
  const boxpp::ClientResult<FourBillFindResponse> answer = client_->findTransaction({
    .auth                    = *authObject,
    .external_transaction_id = transactionUuid,
  });
  if (!answer.ok() || !answer.data)
  {
    spdlog::error("[billing] FourBill transaction finding error - response: {}, uuid: {}, method: {}",
                  refusalText(answer.statusCode, answer.error.value_or("no answer"), ""),
                  transactionUuid.value(),
                  billing_api::toStringStd(method_));
    return std::nullopt;
  }
  if (isRefusal(answer.data->error()))
  {
    spdlog::error("[billing] FourBill transaction finding error - 4bill refused (code {}), uuid: {}; the answer is read all the same",
                  answer.data->error() && answer.data->error()->code() ? std::to_string(*answer.data->error()->code()) : std::string("none"),
                  transactionUuid.value());
  }
  return *answer.data;
}

} // namespace billing::providers::fourbill
