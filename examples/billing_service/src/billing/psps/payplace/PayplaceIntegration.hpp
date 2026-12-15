#pragma once

#include "billing/psps/PspIntegration.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::payplace
{

/// What Payplace's three providers (PayplaceIban, PayplaceCard, PayplaceAppleGooglePay) share as integrations:
/// Payplace calls one deposit webhook and one withdrawal webhook for all three, and the body's service says
/// which provider (and so which commerce account's key) it is about. The webhooks are this base's; each
/// provider derives from it and adds its own payments (PayplaceGateway).
class PayplaceIntegration : public billing::PspIntegration
{
public:
  explicit PayplaceIntegration(billing::Billing& billing) noexcept;

private:
  /// POST /payplace/deposit_webhook (today's processPayplaceDepositWebhook, DepositAPI.cpp:1703-1920): the payin
  /// key of the service the body names under payment-service (IBAN's, or the card's for card, Apple Pay and
  /// Google Pay), the signature base64(SHA1(key + raw body + key)) in x-signature (PayplaceSignature).
  std::optional<BillingFailure> checkDepositSignature(const boxpp::HttpRequest& request) const noexcept override;

  /// POST /payplace/withdrawal_webhook (today's processPayplaceWithdrawalWebhook, WithdrawalAPI.cpp:2089-2226): the
  /// payout key of the service the body names under payout-service (payment_card_uah: the card's, mtb_uah: IBAN's),
  /// the same signature.
  std::optional<BillingFailure> checkWithdrawalSignature(const boxpp::HttpRequest& request) const noexcept override;

  /// An invoice's status (PayplacePp::processDepositWebhook, PayplacePp.cpp:388-826): the invoice read, then its
  /// row recorded (PayplaceDepositWebhook).
  std::optional<BillingFailure> depositWebhook(const boxpp::HttpRequest& request) noexcept override;

  /// A payout's status (PayplacePp::processWithdrawalWebhook, PayplacePp.cpp:924-1243): the invoice read, then its
  /// row recorded (PayplaceWithdrawalWebhook).
  std::optional<BillingFailure> withdrawalWebhook(const boxpp::HttpRequest& request) noexcept override;

  billing::Billing& billing_;
};

} // namespace billing::psps::payplace
