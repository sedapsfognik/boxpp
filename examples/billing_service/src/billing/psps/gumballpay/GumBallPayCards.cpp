#include "billing/psps/gumballpay/GumBallPayCards.hpp"

#include "billing/storage/BillingTx.hpp"

#include <vector>

#include <boxpp/CheckedAccess.hpp>

namespace billing::psps::gumballpay
{

namespace
{

// The player's first KYC card with this mask, or none.
std::optional<KycCardData> cardWithMask(const std::vector<KycCardData>& cards, const std::string& mask) noexcept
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

std::optional<std::string> cardMaskOf(std::string_view cardNumber) noexcept
{
  if (cardNumber.size() != 16)
  {
    return std::nullopt;
  }

  return std::string(boxpp::slice(cardNumber, 0, 6)) + "+" + std::string(boxpp::slice(cardNumber, 12));
}

boxpp::Outcome<std::optional<std::string>> cardRefId(BillingTx& tx, const billing_api::PlayerId& player, const std::string& mask) noexcept
{
  const boxpp::Outcome<std::vector<KycCardData>> cards = boxpp::Outcome<std::vector<KycCardData>>::of(tx.kycCards(player));
  if (!cards.ok())
  {
    return boxpp::Outcome<std::optional<std::string>>::fail(*cards.failure);
  }

  const std::optional<KycCardData> card = cardWithMask(*cards.value, mask);
  return boxpp::Outcome<std::optional<std::string>>::of(card ? std::optional<std::string>(card->verification_id().value()) : std::nullopt);
}

boxpp::Outcome<bool> hasKycCard(BillingTx& tx, const billing_api::PlayerId& player, const std::string& mask) noexcept
{
  const boxpp::Outcome<std::vector<KycCardData>> cards = boxpp::Outcome<std::vector<KycCardData>>::of(tx.kycCards(player));
  if (!cards.ok())
  {
    return boxpp::Outcome<bool>::fail(*cards.failure);
  }

  return boxpp::Outcome<bool>::of(cardWithMask(*cards.value, mask).has_value());
}

} // namespace billing::psps::gumballpay
