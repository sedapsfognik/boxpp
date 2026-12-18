#include "psps/fourbill/FourBillGateway.hpp"

#include "generated/cpp/clients/FourBillApiApiClient.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "psps/fourbill/FourBillAuthentication.hpp"
#include "psps/fourbill/FourBillRefusals.hpp"
#include "psps/fourbill/FourBillTransport.hpp"
#include "psps/transport/PspClientSettings.hpp"

#include <chrono>
#include <utility>

#include <spdlog/spdlog.h>

namespace billing::psps::fourbill
{

namespace
{

std::shared_ptr<billing_api::FourBillApiApiClient> getClient(const std::shared_ptr<boxpp::HttpTransport>& shared, const FourBillSettings& settings) noexcept
{
  return std::make_shared<billing_api::FourBillApiApiClient>(std::make_shared<FourBillTransport>(shared),
                                                             getPspClientSettings(settings.base_url(), settings.timeout()));
}

} // namespace

FourBillGateway::FourBillGateway(const std::shared_ptr<boxpp::HttpTransport>& shared, FourBillSettings settings, billing_api::PspId method) noexcept
  : settings_(std::move(settings))
  , method_(method)
  , client_(getClient(shared, settings_))
{
}

billing_api::PspId FourBillGateway::getMethod() const noexcept
{
  return method_;
}

const FourBillSettings& FourBillGateway::getSettings() const noexcept
{
  return settings_;
}

const FourBillMethodSettings& FourBillGateway::getMethodSettings() const noexcept
{
  return method_ == billing_api::PspId::FourBillMercadoPago ? settings_.mercado_pago() : settings_.pix();
}

std::optional<FourBillAuth> FourBillGateway::getAuth() const noexcept
{
  return getAuthOf(getMethodSettings(), getSessionKey());
}

boxpp::ClientResult<FourBillCreateDepositResponse> FourBillGateway::createDeposit(const FourBillCreateDepositRequest::Fields& request) const noexcept
{
  return client_->createDeposit(request);
}

boxpp::ClientResult<FourBillCreatePayoutResponse> FourBillGateway::createPayout(const FourBillCreatePayoutRequest::Fields& request) const noexcept
{
  return client_->createPayout(request);
}

std::optional<FourBillFindResponse> FourBillGateway::getTransaction(const boxpp::Uuid& transactionUuid) const noexcept
{
  const std::optional<FourBillAuth> auth = getAuth();
  if (!auth)
  {
    spdlog::error("[billing] FourBill transaction finding error - no auth hash (OpenSSL), uuid: {}", transactionUuid.value());
    return std::nullopt;
  }

  const boxpp::ClientResult<FourBillFindResponse> transaction = client_->getTransaction({
    .auth                    = *auth,
    .external_transaction_id = transactionUuid,
  });

  if (!transaction.ok() || !transaction.data)
  {
    spdlog::error("[billing] FourBill transaction finding error - response: {}, uuid: {}, method: {}",
                  getRefusalText(transaction.statusCode, transaction.error.value_or("no answer"), ""),
                  transactionUuid.value(),
                  billing_api::toStringStd(method_));
    return std::nullopt;
  }

  if (isRefusal(transaction.data->error()))
  {
    spdlog::error("[billing] FourBill transaction finding error - 4bill refused (code {}), uuid: {}; the answer is read all the same",
                  transaction.data->error() && transaction.data->error()->code() ? std::to_string(*transaction.data->error()->code()) : std::string("none"),
                  transactionUuid.value());
  }

  return *transaction.data;
}

} // namespace billing::psps::fourbill
