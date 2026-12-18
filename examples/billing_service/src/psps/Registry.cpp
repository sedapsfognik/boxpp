#include "psps/Registry.hpp"

#include "psps/fourbill/FourBillMercadoPagoIntegration.hpp"
#include "psps/fourbill/FourBillPixIntegration.hpp"
#include "psps/gumballpay/GumBallPayIntegration.hpp"
#include "psps/house/InternalCryptoIntegration.hpp"
#include "psps/house/InternalIntegration.hpp"
#include "psps/insideex/InsideExIntegration.hpp"
#include "psps/interkassa/InterkassaIntegration.hpp"
#include "psps/kvitum/KvitumIntegration.hpp"
#include "psps/monofop/MonoFopIntegration.hpp"
#include "psps/p2pay/P2PayIntegration.hpp"
#include "psps/payplace/PayplaceAppleGooglePayIntegration.hpp"
#include "psps/payplace/PayplaceCardIntegration.hpp"
#include "psps/payplace/PayplaceIbanIntegration.hpp"
#include "psps/payplay/PayplayIntegration.hpp"
#include "psps/test/TestIntegration.hpp"
#include "psps/unityfinance/UnityFinanceIntegration.hpp"

namespace billing::psps
{

std::map<billing_api::PspId, std::unique_ptr<PspIntegration>> getAllIntegrations(BillingService& billing) noexcept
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
