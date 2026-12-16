#include "billing/accounts/CardMasks.hpp"

#include "BillingService.hpp"
#include "billing/accounts/CardMaskOrder.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/storage/BillingStorage.hpp"
#include "generated/cpp/models/CardMasksValidator.hpp"

#include <optional>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>

namespace billing::accounts
{

boxpp::Outcome<CardMasks> cardMasks(BillingService& billing, const billing_api::PlayerId& player) noexcept
{
  const boxpp::Outcome<std::vector<KycCardData>> cards = boxpp::Outcome<std::vector<KycCardData>>::of(billing.storage().kycCards(player));
  if (!cards.ok())
  {
    return boxpp::Outcome<CardMasks>::fail(*cards.failure);
  }

  // TODO(billing): today the latest approved deposit is the newest by created_at (PD:474-481); here the newest by
  // row id, the same order for rows billing writes.
  const boxpp::Outcome<std::vector<PaymentTransactionData>> approved = boxpp::Outcome<std::vector<PaymentTransactionData>>::of(
    billing.storage().playerRows(player, {billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider}, std::nullopt));
  if (!approved.ok())
  {
    return boxpp::Outcome<CardMasks>::fail(*approved.failure);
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
    latest && latest->psp_response() ? std::optional<std::string>(std::string(latest->psp_response()->value())) : std::nullopt;
  return boxpp::Outcome<CardMasks>::of(expectValid(CardMasksValidator::create({.masks = orderedCardMasks(masks, response)}), "CardMasks"));
}

} // namespace billing::accounts
