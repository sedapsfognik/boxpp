#include "billing/psps/payplace/PayplaceMatches.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/crypto/Hashing.hpp"
#include "billing/psps/payplace/PayplaceCardMasks.hpp"
#include "billing/psps/payplace/PayplacePurposeText.hpp"
#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "generated/cpp/models/psps/PayplaceMatchValidator.hpp"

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

std::string storedFullName(const KycPersonalData& kyc) noexcept
{
  return trimmed(kyc.full_name().value_or(""));
}

std::string storedTaxId(const KycPersonalData& kyc) noexcept
{
  return kyc.document_id().value_or("");
}

} // namespace

boxpp::ServiceResult<PayplaceMatch>
personMatch(const std::optional<KycPersonalData>& kyc, std::string_view callbackName, std::string_view callbackTaxId) noexcept
{
  if (!kyc)
  {
    spdlog::error("[payplace] player personal data is empty");
    return boxpp::ServiceResult<PayplaceMatch>::ofError(internal(billing_api::DepositErrorCode::DepositInsufficientData, "internal error"));
  }

  const std::string storedName = storedFullName(*kyc);
  const std::string storedTax  = storedTaxId(*kyc);
  const bool namesMatch        = callbackName.empty() || crypto::toLower(callbackName) == crypto::toLower(storedName);
  const bool taxIdsMatch       = callbackTaxId.empty() || callbackTaxId == storedTax;
  const std::string name       = std::string(callbackName);
  const std::string taxId      = std::string(callbackTaxId);
  if (!namesMatch && !taxIdsMatch)
  {
    return boxpp::ServiceResult<PayplaceMatch>::of(held(billing_api::TransactionType::DepositRefundedByPrmPersonMismatch,
                                                        "Full name and tax ID mismatch: full name received '" + name + "', stored '" + storedName +
                                                          "'; tax ID received '" + taxId + "', stored '" + storedTax + "'"));
  }

  if (!namesMatch)
  {
    return boxpp::ServiceResult<PayplaceMatch>::of(
      held(billing_api::TransactionType::DepositRefundedByPrmPersonMismatch, "Full name mismatch: received '" + name + "', stored '" + storedName + "'"));
  }

  if (!taxIdsMatch)
  {
    return boxpp::ServiceResult<PayplaceMatch>::of(
      held(billing_api::TransactionType::DepositRefundedByPrmPersonMismatch, "Tax ID mismatch: received '" + taxId + "', stored '" + storedTax + "'"));
  }

  return boxpp::ServiceResult<PayplaceMatch>::of(matched(std::nullopt));
}

PayplaceMatch cardMatch(const PayplaceInvoiceAttributes& attributes, const std::vector<KycCardData>& verifiedCards) noexcept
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

  const std::string mask = normalizedCardMask(*rawMask);
  std::string verifiedMasks;
  for (const KycCardData& card : verifiedCards)
  {
    if (!card.card_mask())
    {
      // TODO(billing): today's query reads every row, a NULL mask as its empty value; it never matches.
      continue;
    }

    const std::string stored = std::string(card.card_mask()->value());
    if (cardMaskMatches(stored, maskPrefix(mask), maskSuffix(mask)))
    {
      return matched(std::nullopt);
    }

    verifiedMasks += (verifiedMasks.empty() ? "" : ", ") + stored;
  }

  return held(billing_api::TransactionType::DepositRefundedByPrmNonVerifiedCard,
              "Card mask '" + mask + "' not found among verified cards of the player [" + verifiedMasks + "]");
}

std::optional<billing_api::TransactionType> heldAs(const PayplaceMatch& match) noexcept
{
  return match.held_as() ? boxpp::fromInt<billing_api::TransactionType>(*match.held_as()) : std::nullopt;
}

PayplaceMatch accountMatch(const std::optional<KycPersonalData>& kyc, const PayplaceInvoiceAttributes& attributes) noexcept
{
  if (!kyc)
  {
    return held(billing_api::TransactionType::DepositRefundedByPrmNonVerifiedAccount, "No personal data found for player");
  }

  const std::string playerTaxId = storedTaxId(*kyc);
  const std::string senderTaxId = attributes.payload() ? attributes.payload()->sender_identifycode().value_or("") : std::string();
  if (!senderTaxId.empty() && !playerTaxId.empty() && senderTaxId == playerTaxId)
  {
    return matched("Tax ID matched via sender_identifycode");
  }

  const std::string purpose = attributes.payload() ? attributes.payload()->platpurpose().value_or("") : std::string();
  if (!purpose.empty() && !playerTaxId.empty())
  {
    const std::string purposeTaxId = taxIdInPurpose(purpose);
    if (purposeTaxId == playerTaxId)
    {
      const std::string storedName = storedFullName(*kyc);
      const std::string payerName  = fullNameInPurpose(purpose, storedName);
      if (payerName.empty())
      {
        return matched("Tax ID '" + playerTaxId + "' matched in platpurpose; full name not found");
      }

      if (!storedName.empty() && crypto::toLower(payerName) != crypto::toLower(storedName))
      {
        return matched("Tax ID '" + playerTaxId + "' matched in platpurpose; full name mismatch: received '" + payerName + "', stored '" + storedName + "'");
      }

      return matched("Tax ID '" + playerTaxId + "' and full name matched in platpurpose");
    }

    if (!purposeTaxId.empty())
    {
      return held(billing_api::TransactionType::DepositRefundedByPrmPersonMismatch,
                  "Tax ID mismatch: received '" + purposeTaxId + "', stored '" + playerTaxId + "'");
    }
  }

  return held(billing_api::TransactionType::DepositRefundedByPrmNonVerifiedAccount, "Tax ID not found in sender_identifycode or platpurpose");
}

} // namespace billing::psps::payplace
