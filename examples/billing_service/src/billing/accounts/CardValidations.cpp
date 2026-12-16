#include "billing/accounts/CardValidations.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/storage/BillingStorage.hpp"
#include "generated/cpp/models/CardValidatedValidator.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

#include <string_view>

namespace billing::accounts
{

namespace
{

bool allDigits(std::string_view text) noexcept
{
  return std::all_of(text.begin(),
                     text.end(),
                     [](char character)
                     {
                       return character >= '0' && character <= '9';
                     });
}

std::int64_t microsecondsSinceEpoch(std::chrono::system_clock::time_point time) noexcept
{
  return std::chrono::duration_cast<std::chrono::microseconds>(time.time_since_epoch()).count();
}

CardValidated validatedAt(std::int64_t microseconds) noexcept
{
  return expectValid(CardValidatedValidator::create({.requested_at = microseconds}), "CardValidated");
}

} // namespace

std::optional<std::string> cardMaskOf(const std::string& cardNumber) noexcept
{
  if (cardNumber.size() != 16)
  {
    return std::nullopt;
  }

  const std::string_view first = boxpp::slice(cardNumber, 0, 6);
  const std::string_view last  = boxpp::slice(cardNumber, 12);
  // Today's mask must match ^[0-9]{6}\+[0-9]{4}$ (DA:917-920).
  if (!allDigits(first) || !allDigits(last))
  {
    return std::nullopt;
  }

  return std::string(first) + "+" + std::string(last);
}

boxpp::ServiceResult<CardValidated> validateCard(BillingService& billing, const billing_api::PlayerId& player, const CardValidation& validation) noexcept
{
  if (validation.psp_id() != billing_api::PspId::GumBallPay)
  {
    return boxpp::ServiceResult<CardValidated>::ofError(badRequest(billing_api::DepositErrorCode::InvalidPaymentProviderId,
                                                                   "invalid psp_id: " + std::to_string(static_cast<std::uint32_t>(validation.psp_id()))));
  }

  const std::string& cardNumber = validation.card_number();
  if (cardNumber.size() != 16)
  {
    // TODO(billing): today's text quotes the card number in full (DA:913-916); kept in the answer, never logged.
    return boxpp::ServiceResult<CardValidated>::ofError(badRequest(billing_api::DepositErrorCode::InvalidCardNumber, "invalid card_number: " + cardNumber));
  }

  const std::optional<std::string> mask = cardMaskOf(cardNumber);
  if (!mask)
  {
    return boxpp::ServiceResult<CardValidated>::ofError(
      badRequest(billing_api::DepositErrorCode::InvalidCardNumber,
                 "invalid card mask: " + std::string(boxpp::slice(cardNumber, 0, 6)) + "+" + std::string(boxpp::slice(cardNumber, 12))));
  }

  const boxpp::StorageResult<std::vector<KycCardData>> cards = billing.storage().kycCards(player);
  if (!cards.ok())
  {
    return boxpp::ServiceResult<CardValidated>::ofError(boxpp::errorOf(cards));
  }

  // The cards come oldest first: the first with this mask (DA:925-933).
  for (const KycCardData& card : *cards.value)
  {
    if (card.card_mask() && card.card_mask()->value() == *mask)
    {
      return boxpp::ServiceResult<CardValidated>::of(validatedAt(microsecondsSinceEpoch(card.created_at())));
    }
  }

  // TODO(account_service): today the mask goes by e-mail (CardMask.csv, subject "Whitelist") to
  // payments.gum_ball_pay.whitelist_emails from a detached thread (DA:935-960); billing sends no e-mail. It should
  // be an event account_service mails; nothing is sent, the answer is today's.
  return boxpp::ServiceResult<CardValidated>::of(validatedAt(microsecondsSinceEpoch(std::chrono::system_clock::now())));
}

} // namespace billing::accounts
