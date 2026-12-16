#include "billing/psps/payplace/PayplaceVariants.hpp"

namespace billing::psps::payplace
{

const PayplaceAccounts& accountsOf(const PayplaceSettings& settings, billing_api::PspId psp) noexcept
{
  return psp == billing_api::PspId::PayplaceIban ? settings.iban() : settings.card();
}

billing_api::PayplaceService payinServiceOf(billing_api::PspId psp, const std::optional<std::string>& platform) noexcept
{
  if (psp == billing_api::PspId::PayplaceIban)
  {
    return billing_api::PayplaceService::MtbUahInvoice;
  }

  if (psp == billing_api::PspId::PayplaceCard)
  {
    return billing_api::PayplaceService::PaymentCardUahHpp;
  }

  return isApplePlatform(platform) ? billing_api::PayplaceService::ApplePayUahHpp : billing_api::PayplaceService::GooglePayUahHpp;
}

billing_api::PayplaceService payoutServiceOf(billing_api::PspId psp) noexcept
{
  return psp == billing_api::PspId::PayplaceIban ? billing_api::PayplaceService::MtbUahPayout : billing_api::PayplaceService::PaymentCardUah;
}

bool isApplePlatform(const std::optional<std::string>& platform) noexcept
{
  if (!platform)
  {
    return false;
  }

  return *platform == "ios" || *platform == "macos" || *platform == "osx" || *platform == "apple computer, inc.";
}

std::optional<billing_api::PspId> depositPspOf(const std::optional<billing_api::PayplaceService>& service) noexcept
{
  if (!service)
  {
    return std::nullopt;
  }

  switch (*service)
  {
    case billing_api::PayplaceService::MtbUahInvoice:
      return billing_api::PspId::PayplaceIban;
    case billing_api::PayplaceService::PaymentCardUahHpp:
      return billing_api::PspId::PayplaceCard;
    case billing_api::PayplaceService::ApplePayUahHpp:
    case billing_api::PayplaceService::GooglePayUahHpp:
      // Apple Pay and Google Pay share the card's commerce account, and so its key (DepositAPI.cpp:1745).
      return billing_api::PspId::PayplaceAppleGooglePay;
    case billing_api::PayplaceService::PaymentCardUah:
    case billing_api::PayplaceService::MtbUahPayout:
      return std::nullopt;
  }

  return std::nullopt;
}

std::optional<billing_api::PspId> withdrawalPspOf(const std::optional<billing_api::PayplaceService>& service) noexcept
{
  if (service == billing_api::PayplaceService::PaymentCardUah)
  {
    return billing_api::PspId::PayplaceCard;
  }

  if (service == billing_api::PayplaceService::MtbUahPayout)
  {
    return billing_api::PspId::PayplaceIban;
  }

  return std::nullopt;
}

} // namespace billing::psps::payplace
