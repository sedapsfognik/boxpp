#include "generated/cpp/models/CardValidatedValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

#include <string_view>

// Today's POST /public/validate_card (validateCardNumber, DA:889-984): GumBallPay only, a 16-digit card. A
// refusal answers 400, a database that failed 503.

boxpp::ServiceResult<CardValidated> BillingService::validateCard(const billing_api::PlayerId& player, const CardValidation& validation) noexcept
{
  if (const std::optional<boxpp::ServiceError> cardValidationRefusal = getCardValidationRefusal(validation))
  {
    return boxpp::ServiceResult<CardValidated>::ofError(as400Or503(*cardValidationRefusal));
  }

  const boxpp::StorageResult<std::vector<KycCardData>> kycCards = getStorage().getKycCards(player);
  if (!kycCards.ok())
  {
    return boxpp::ServiceResult<CardValidated>::ofError(as400Or503(boxpp::asServiceError(boxpp::errorOf(kycCards))));
  }

  // TODO(account_service): today a mask KYC doesn't know goes by e-mail (CardMask.csv, subject "Whitelist") to
  // payments.gum_ball_pay.whitelist_emails from a detached thread (DA:935-960); billing sends no e-mail. It should
  // be an event account_service mails; nothing is sent, the answer is today's.
  return boxpp::ServiceResult<CardValidated>::of(getCardValidated(validation, *kycCards.value, std::chrono::system_clock::now()));
}

std::optional<std::string> BillingService::getCardMask(const std::string& cardNumber) noexcept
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

std::optional<boxpp::ServiceError> BillingService::getCardValidationRefusal(const CardValidation& validation) noexcept
{
  if (validation.psp_id() != billing_api::PspId::GumBallPay)
  {
    return billing::badRequest(billing_api::DepositErrorCode::InvalidPaymentProviderId,
                               "invalid psp_id: " + std::to_string(static_cast<std::uint32_t>(validation.psp_id())));
  }

  const std::string& cardNumber = validation.card_number();
  if (cardNumber.size() != 16)
  {
    // TODO(billing): today's text quotes the card number in full (DA:913-916); kept in the answer, never logged.
    return billing::badRequest(billing_api::DepositErrorCode::InvalidCardNumber, "invalid card_number: " + cardNumber);
  }

  if (!getCardMask(cardNumber))
  {
    return billing::badRequest(billing_api::DepositErrorCode::InvalidCardNumber,
                               "invalid card mask: " + std::string(boxpp::slice(cardNumber, 0, 6)) + "+" + std::string(boxpp::slice(cardNumber, 12)));
  }

  return std::nullopt;
}

CardValidated BillingService::getCardValidated(const CardValidation& validation,
                                               const std::vector<KycCardData>& cardsOldestFirst,
                                               const std::chrono::system_clock::time_point now) noexcept
{
  // The first card with this mask (DA:925-933), else now. The validation was checked: the card has a mask.
  const std::string mask = getCardMask(validation.card_number()).value_or("");

  const auto first = std::find_if(cardsOldestFirst.begin(),
                                  cardsOldestFirst.end(),
                                  [&mask](const KycCardData& card)
                                  {
                                    return card.card_mask() && card.card_mask()->value() == mask;
                                  });

  const std::chrono::system_clock::time_point at = first != cardsOldestFirst.end() ? first->created_at() : now;
  return billing::expectValid(CardValidatedValidator::create({.requested_at = getMicrosecondsSinceEpoch(at)}), "CardValidated");
}

bool BillingService::allDigits(const std::string_view text) noexcept
{
  return std::all_of(text.begin(),
                     text.end(),
                     [](const char character)
                     {
                       return character >= '0' && character <= '9';
                     });
}

std::int64_t BillingService::getMicrosecondsSinceEpoch(const std::chrono::system_clock::time_point time) noexcept
{
  return std::chrono::duration_cast<std::chrono::microseconds>(time.time_since_epoch()).count();
}
