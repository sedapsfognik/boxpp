#include "billing/psps/Registry.hpp"

#include "billing/psps/fourbill/FourBillMercadoPagoIntegration.hpp"
#include "billing/psps/fourbill/FourBillPixIntegration.hpp"
#include "billing/psps/gumballpay/GumBallPayIntegration.hpp"
#include "billing/psps/house/InternalCryptoIntegration.hpp"
#include "billing/psps/house/InternalIntegration.hpp"
#include "billing/psps/insideex/InsideExIntegration.hpp"
#include "billing/psps/interkassa/InterkassaIntegration.hpp"
#include "billing/psps/kvitum/KvitumIntegration.hpp"
#include "billing/psps/monofop/MonoFopIntegration.hpp"
#include "billing/psps/p2pay/P2PayIntegration.hpp"
#include "billing/psps/payplace/PayplaceAppleGooglePayIntegration.hpp"
#include "billing/psps/payplace/PayplaceCardIntegration.hpp"
#include "billing/psps/payplace/PayplaceIbanIntegration.hpp"
#include "billing/psps/payplay/PayplayIntegration.hpp"
#include "billing/psps/test/TestIntegration.hpp"
#include "billing/psps/unityfinance/UnityFinanceIntegration.hpp"

namespace billing::psps
{

std::map<billing_api::PspId, std::unique_ptr<PspIntegration>> allIntegrations(BillingService& billing) noexcept
{
  std::map<billing_api::PspId, std::unique_ptr<PspIntegration>> integrations;
  integrations.emplace(billing_api::PspId::InterKassa, std::make_unique<interkassa::InterkassaIntegration>(billing));
  integrations.emplace(billing_api::PspId::Test, std::make_unique<test::TestIntegration>(billing));
  integrations.emplace(billing_api::PspId::Internal, std::make_unique<house::InternalIntegration>(billing));
  integrations.emplace(billing_api::PspId::GumBallPay, std::make_unique<gumballpay::GumBallPayIntegration>(billing));
  integrations.emplace(billing_api::PspId::P2Pay, std::make_unique<p2pay::P2PayIntegration>(billing));
  integrations.emplace(billing_api::PspId::Kvitum, std::make_unique<kvitum::KvitumIntegration>(billing));
  integrations.emplace(billing_api::PspId::MonoFop, std::make_unique<monofop::MonoFopIntegration>(billing));
  integrations.emplace(billing_api::PspId::InternalCrypto, std::make_unique<house::InternalCryptoIntegration>(billing));
  integrations.emplace(billing_api::PspId::FourBillPix, std::make_unique<fourbill::FourBillPixIntegration>(billing));
  integrations.emplace(billing_api::PspId::UnityFinance, std::make_unique<unityfinance::UnityFinanceIntegration>(billing));
  integrations.emplace(billing_api::PspId::InsideEx, std::make_unique<insideex::InsideExIntegration>(billing));
  integrations.emplace(billing_api::PspId::Payplay, std::make_unique<payplay::PayplayIntegration>(billing));
  integrations.emplace(billing_api::PspId::FourBillMercadoPago, std::make_unique<fourbill::FourBillMercadoPagoIntegration>(billing));
  integrations.emplace(billing_api::PspId::PayplaceIban, std::make_unique<payplace::PayplaceIbanIntegration>(billing));
  integrations.emplace(billing_api::PspId::PayplaceCard, std::make_unique<payplace::PayplaceCardIntegration>(billing));
  integrations.emplace(billing_api::PspId::PayplaceAppleGooglePay, std::make_unique<payplace::PayplaceAppleGooglePayIntegration>(billing));
  return integrations;
}

} // namespace billing::psps
