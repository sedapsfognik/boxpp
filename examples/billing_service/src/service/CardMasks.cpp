#include "generated/cpp/models/CardMasksValidator.hpp"
#include "logic/accounts/CardMaskOrder.hpp"
#include "logic/core/ExpectValid.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"

#include <optional>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// Today's GET /public/player_card_masks (getPlayerCardMasks, DA:986-1007 → PD:462-500). Every failure answers
// 503.

boxpp::ServiceResult<CardMasks> BillingService::getCardMasks(const billing_api::PlayerId& player) noexcept
{
  const boxpp::StorageResult<std::vector<KycCardData>> kycCards = getStorage().getKycCards(player);
  if (!kycCards.ok())
  {
    return boxpp::ServiceResult<CardMasks>::ofError(as503(boxpp::asServiceError(boxpp::errorOf(kycCards))));
  }

  // TODO(billing): today the latest approved deposit is the newest by created_at (PD:474-481); here the newest by
  // row id, the same order for rows billing writes.
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> approved =
    getStorage().getPlayerRows(player, {billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider}, std::nullopt);

  if (!approved.ok())
  {
    return boxpp::ServiceResult<CardMasks>::ofError(as503(boxpp::asServiceError(boxpp::errorOf(approved))));
  }

  return boxpp::ServiceResult<CardMasks>::of(getCardMasksOf(*kycCards.value, *approved.value));
}

CardMasks BillingService::getCardMasksOf(const std::vector<KycCardData>& cards, const std::vector<PaymentTransactionData>& approvedNewestFirst) noexcept
{
  std::vector<billing_api::CardMask> masks;
  for (const KycCardData& card : cards)
  {
    if (card.card_mask())
    {
      masks.push_back(*card.card_mask());
    }
  }

  const PaymentTransactionData* const latest = boxpp::firstOf(approvedNewestFirst);

  const std::optional<std::string> response =
    latest && latest->psp_response() ? std::optional<std::string>(std::string(latest->psp_response()->value())) : std::nullopt;

  return billing::expectValid(CardMasksValidator::create({.masks = billing::accounts::getOrderedCardMasks(masks, response)}), "CardMasks");
}
