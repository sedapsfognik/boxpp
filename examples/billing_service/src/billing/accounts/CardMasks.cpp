#include "billing/accounts/CardMasks.hpp"

#include "billing/accounts/CardMaskOrder.hpp"
#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/storage/PaymentMethods.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "generated/cpp/models/CardMasksValidator.hpp"

#include <optional>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>

namespace billing::accounts
{

Outcome<CardMasks> cardMasks(Billing& billing, const billing_api::PlayerId& player) noexcept
{
  const Outcome<std::vector<KycCardData>> cards = billing.storage().read<std::vector<KycCardData>>(
    [&player](BillingTx& tx)
    {
      return storage::kycCards(tx, player);
    });
  if (!cards.ok())
  {
    return Outcome<CardMasks>::fail(*cards.failure);
  }
  // TODO(billing): today the latest approved deposit is the newest by created_at (PD:474-481); here the newest by
  // row id, the same order for rows billing writes.
  const Outcome<std::vector<PaymentTransactionData>> approved = billing.storage().read<std::vector<PaymentTransactionData>>(
    [&player](BillingTx& tx)
    {
      return storage::playerRows(tx, player, {billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider}, std::nullopt);
    });
  if (!approved.ok())
  {
    return Outcome<CardMasks>::fail(*approved.failure);
  }
  std::vector<billing_api::CardMask> masks;
  for (const KycCardData& card : *cards.value)
  {
    if (card.card_mask())
    {
      masks.push_back(*card.card_mask());
    }
  }
  const PaymentTransactionData* const latest = boxpp::firstOf(*approved.value);
  const std::optional<std::string> response =
    latest && latest->payment_provider_response() ? std::optional<std::string>(std::string(latest->payment_provider_response()->value())) : std::nullopt;
  return Outcome<CardMasks>::of(expectValid(CardMasksValidator::create(CardMasks::Fields{.masks = orderedCardMasks(masks, response)}), "CardMasks"));
}

} // namespace billing::accounts
