#include "psps/fourbill/FourBillRouting.hpp"

#include "generated/cpp/enums/PspIdConversions.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"

#include <utility>

namespace billing::psps::fourbill
{

namespace
{

bool isFourBill(billing_api::PspId psp) noexcept
{
  return psp == billing_api::PspId::FourBillPix || psp == billing_api::PspId::FourBillMercadoPago;
}

} // namespace

std::shared_ptr<FourBillGateway> getGateway(const BillingService& billing, billing_api::PspId method) noexcept
{
  const std::optional<FourBillSettings>& fourbill = billing.getSettings().psps().fourbill();
  if (!fourbill || !isFourBill(method))
  {
    return nullptr;
  }

  return std::make_shared<FourBillGateway>(billing.clientTransport(), *fourbill, method);
}

boxpp::ServiceResult<std::shared_ptr<FourBillGateway>> getGatewayForPayment(const BillingService& billing, billing_api::PspId psp) noexcept
{
  if (!isFourBill(psp))
  {
    return boxpp::ServiceResult<std::shared_ptr<FourBillGateway>>::ofError(badRequest("can't handle payment provider: " + billing_api::toStringStd(psp)));
  }

  std::shared_ptr<FourBillGateway> gateway = getGateway(billing, psp);
  if (!gateway)
  {
    return boxpp::ServiceResult<std::shared_ptr<FourBillGateway>>::ofError(internal("4bill has no settings (psps.fourbill)"));
  }

  return boxpp::ServiceResult<std::shared_ptr<FourBillGateway>>::of(std::move(gateway));
}

} // namespace billing::psps::fourbill
