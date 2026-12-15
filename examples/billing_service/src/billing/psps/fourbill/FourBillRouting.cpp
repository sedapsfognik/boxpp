#include "billing/psps/fourbill/FourBillRouting.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/Failures.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"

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

std::shared_ptr<FourBillGateway> gatewayOf(const Billing& billing, billing_api::PspId method) noexcept
{
  const std::optional<FourBillSettings>& settings = billing.settings().psps().fourbill();
  if (!settings || !isFourBill(method))
  {
    return nullptr;
  }
  return std::make_shared<FourBillGateway>(billing.transport(), *settings, method);
}

Outcome<std::shared_ptr<FourBillGateway>> gatewayForPayment(const Billing& billing, billing_api::PspId psp) noexcept
{
  if (!isFourBill(psp))
  {
    return Outcome<std::shared_ptr<FourBillGateway>>::fail(badRequest("can't handle payment provider: " + billing_api::toStringStd(psp)));
  }
  std::shared_ptr<FourBillGateway> gateway = gatewayOf(billing, psp);
  if (!gateway)
  {
    return Outcome<std::shared_ptr<FourBillGateway>>::fail(internal("4bill has no settings (psps.fourbill)"));
  }
  return Outcome<std::shared_ptr<FourBillGateway>>::of(std::move(gateway));
}

} // namespace billing::psps::fourbill
