#include "psps/gumballpay/GumBallPayCards.hpp"

#include "storage/BillingTx.hpp"

#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::psps::gumballpay
{

namespace
{

// The player's first KYC card with this mask, or none.
std::optional<KycCardData> getCardWithMask(const std::vector<KycCardData>& cards, const std::string& mask) noexcept
{
  for (const KycCardData& card : cards)
  {
    if (card.card_mask() && card.card_mask()->value() == mask)
    {
      return card;
    }
  }

  return std::nullopt;
}

} // namespace

std::optional<std::string> getCardMask(std::string_view cardNumber) noexcept
{
  if (cardNumber.size() != 16)
  {
    return std::nullopt;
  }

  return std::string(boxpp::slice(cardNumber, 0, 6)) + "+" + std::string(boxpp::slice(cardNumber, 12));
}

boxpp::ServiceResult<std::optional<std::string>> getCardRefId(BillingTx& tx, const billing_api::PlayerId& player, const std::string& mask) noexcept
{
  const boxpp::StorageResult<std::vector<KycCardData>> kycCards = tx.getKycCards(player);
  if (!kycCards.ok())
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(boxpp::errorOf(kycCards));
  }

  const std::optional<KycCardData> cardWithMask = getCardWithMask(*kycCards.value, mask);
  return boxpp::ServiceResult<std::optional<std::string>>::of(cardWithMask ? std::optional<std::string>(cardWithMask->verification_id().value())
                                                                           : std::nullopt);
}

boxpp::ServiceResult<bool> hasKycCard(BillingTx& tx, const billing_api::PlayerId& player, const std::string& mask) noexcept
{
  const boxpp::StorageResult<std::vector<KycCardData>> kycCards = tx.getKycCards(player);
  if (!kycCards.ok())
  {
    return boxpp::ServiceResult<bool>::ofError(boxpp::errorOf(kycCards));
  }

  return boxpp::ServiceResult<bool>::of(getCardWithMask(*kycCards.value, mask).has_value());
}

} // namespace billing::psps::gumballpay
