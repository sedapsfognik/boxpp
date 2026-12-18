#include "psps/payplace/PayplaceMatches.hpp"

#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "generated/cpp/models/psps/PayplaceMatchValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/crypto/Hashing.hpp"
#include "psps/payplace/PayplaceCardMasks.hpp"
#include "psps/payplace/PayplacePurposeText.hpp"

#include <string>

#include <spdlog/spdlog.h>

namespace billing::psps::payplace
{

namespace
{

PayplaceMatch matched(std::optional<std::string> commentary) noexcept
{
  return expectValid(PayplaceMatchValidator::create({
                       .held_as    = std::nullopt,
                       .commentary = std::move(commentary),
                     }),
                     "PayplaceMatch");
}

PayplaceMatch held(billing_api::TransactionType type, std::string commentary) noexcept
{
  return expectValid(PayplaceMatchValidator::create({
                       .held_as    = billing_api::toInt(type),
                       .commentary = std::move(commentary),
                     }),
                     "PayplaceMatch");
}

std::string getStoredFullName(const KycPersonalData& kyc) noexcept
{
  return trimmed(kyc.full_name().value_or(""));
}

std::string getStoredTaxId(const KycPersonalData& kyc) noexcept
{
  return kyc.document_id().value_or("");
}

} // namespace

boxpp::ServiceResult<PayplaceMatch>
getPersonMatch(const std::optional<KycPersonalData>& kyc, std::string_view callbackName, std::string_view callbackTaxId) noexcept
{
  if (!kyc)
  {
    spdlog::error("[payplace] player personal data is empty");
    return boxpp::ServiceResult<PayplaceMatch>::ofError(internal(billing_api::DepositErrorCode::DepositInsufficientData, "internal error"));
  }

  const std::string storedFullName = getStoredFullName(*kyc);
  const std::string storedTaxId    = getStoredTaxId(*kyc);
  const bool namesMatch            = callbackName.empty() || crypto::toLower(callbackName) == crypto::toLower(storedFullName);
  const bool taxIdsMatch           = callbackTaxId.empty() || callbackTaxId == storedTaxId;
  const std::string name           = std::string(callbackName);
  const std::string taxId          = std::string(callbackTaxId);
  if (!namesMatch && !taxIdsMatch)
  {
    return boxpp::ServiceResult<PayplaceMatch>::of(held(billing_api::TransactionType::DepositRefundedByPrmPersonMismatch,
                                                        "Full name and tax ID mismatch: full name received '" + name + "', stored '" + storedFullName +
                                                          "'; tax ID received '" + taxId + "', stored '" + storedTaxId + "'"));
  }

  if (!namesMatch)
  {
    return boxpp::ServiceResult<PayplaceMatch>::of(
      held(billing_api::TransactionType::DepositRefundedByPrmPersonMismatch, "Full name mismatch: received '" + name + "', stored '" + storedFullName + "'"));
  }

  if (!taxIdsMatch)
  {
    return boxpp::ServiceResult<PayplaceMatch>::of(
      held(billing_api::TransactionType::DepositRefundedByPrmPersonMismatch, "Tax ID mismatch: received '" + taxId + "', stored '" + storedTaxId + "'"));
  }

  return boxpp::ServiceResult<PayplaceMatch>::of(matched(std::nullopt));
}

PayplaceMatch getCardMatch(const PayplaceInvoiceAttributes& attributes, const std::vector<KycCardData>& verifiedCards) noexcept
{
  if (!attributes.payload() || !attributes.payload()->payment_card())
  {
    return held(billing_api::TransactionType::DepositRefundedByPrmNonVerifiedCard, "No payment card data in payload from payment provider");
  }

  const std::optional<std::string>& rawMask = attributes.payload()->payment_card()->mask();
  if (!rawMask)
  {
    return held(billing_api::TransactionType::DepositRefundedByPrmNonVerifiedCard, "No card mask in payload from payment provider");
  }

  const std::string normalizedCardMask = getNormalizedCardMask(*rawMask);
  std::string verifiedMasks;
  for (const KycCardData& card : verifiedCards)
  {
    if (!card.card_mask())
    {
      // TODO(billing): today's query reads every row, a NULL mask as its empty value; it never matches.
      continue;
    }

    const std::string stored = std::string(card.card_mask()->value());
    if (cardMaskMatches(stored, getMaskPrefix(normalizedCardMask), getMaskSuffix(normalizedCardMask)))
    {
      return matched(std::nullopt);
    }

    verifiedMasks += (verifiedMasks.empty() ? "" : ", ") + stored;
  }

  return held(billing_api::TransactionType::DepositRefundedByPrmNonVerifiedCard,
              "Card mask '" + normalizedCardMask + "' not found among verified cards of the player [" + verifiedMasks + "]");
}

std::optional<billing_api::TransactionType> getHeldAs(const PayplaceMatch& match) noexcept
{
  return match.held_as() ? boxpp::fromInt<billing_api::TransactionType>(*match.held_as()) : std::nullopt;
}

PayplaceMatch getAccountMatch(const std::optional<KycPersonalData>& kyc, const PayplaceInvoiceAttributes& attributes) noexcept
{
  if (!kyc)
  {
    return held(billing_api::TransactionType::DepositRefundedByPrmNonVerifiedAccount, "No personal data found for player");
  }

  const std::string storedTaxId = getStoredTaxId(*kyc);
  const std::string senderTaxId = attributes.payload() ? attributes.payload()->sender_identifycode().value_or("") : std::string();
  if (!senderTaxId.empty() && !storedTaxId.empty() && senderTaxId == storedTaxId)
  {
    return matched("Tax ID matched via sender_identifycode");
  }

  const std::string purpose = attributes.payload() ? attributes.payload()->platpurpose().value_or("") : std::string();
  if (!purpose.empty() && !storedTaxId.empty())
  {
    const std::string taxIdInPurpose = getTaxIdInPurpose(purpose);
    if (taxIdInPurpose == storedTaxId)
    {
      const std::string storedFullName    = getStoredFullName(*kyc);
      const std::string fullNameInPurpose = getFullNameInPurpose(purpose, storedFullName);
      if (fullNameInPurpose.empty())
      {
        return matched("Tax ID '" + storedTaxId + "' matched in platpurpose; full name not found");
      }

      if (!storedFullName.empty() && crypto::toLower(fullNameInPurpose) != crypto::toLower(storedFullName))
      {
        return matched("Tax ID '" + storedTaxId + "' matched in platpurpose; full name mismatch: received '" + fullNameInPurpose + "', stored '" +
                       storedFullName + "'");
      }

      return matched("Tax ID '" + storedTaxId + "' and full name matched in platpurpose");
    }

    if (!taxIdInPurpose.empty())
    {
      return held(billing_api::TransactionType::DepositRefundedByPrmPersonMismatch,
                  "Tax ID mismatch: received '" + taxIdInPurpose + "', stored '" + storedTaxId + "'");
    }
  }

  return held(billing_api::TransactionType::DepositRefundedByPrmNonVerifiedAccount, "Tax ID not found in sender_identifycode or platpurpose");
}

} // namespace billing::psps::payplace
