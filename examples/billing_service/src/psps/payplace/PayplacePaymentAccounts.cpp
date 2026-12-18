#include "psps/payplace/PayplacePaymentAccounts.hpp"

#include "generated/cpp/models/storage/NewPlayerPaymentMethodDataValidator.hpp"
#include "generated/cpp/types/PaymentAccount.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/payplace/PayplaceCardMasks.hpp"
#include "psps/payplace/PayplacePurposeText.hpp"
#include "storage/BillingTx.hpp"

#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <spdlog/spdlog.h>

namespace billing::psps::payplace
{

namespace
{

bool onlyDigits(std::string_view text) noexcept
{
  for (const char character : text)
  {
    if (character < '0' || character > '9')
    {
      return false;
    }
  }

  return true;
}

/// Today's savePaymentMethod(player, provider, "", account) (PspMysqlImpl.cpp:171-204).
std::optional<boxpp::ServiceError> saveAccount(BillingTx& tx, billing_api::PspId psp, const billing_api::PlayerId& player, const std::string& account) noexcept
{
  const std::optional<billing_api::PaymentAccount> paymentAccount = billing_api::PaymentAccount::create(account).value;
  if (!paymentAccount)
  {
    spdlog::error("[payplace] player {}: an account of {} characters isn't a payment account; not saved", player.value(), account.size());
    return std::nullopt;
  }

  const boxpp::CreateResult<NewPlayerPaymentMethodData> method = NewPlayerPaymentMethodDataValidator::create({
    .player_id       = player,
    .psp_id          = psp,
    .data            = payments::getPayload(""),
    .payment_account = paymentAccount,
  });

  if (!method.model)
  {
    spdlog::error("[payplace] player {}: payment method not saved: {}", player.value(), method.error.value_or(""));
    return std::nullopt;
  }

  const boxpp::StorageResult<PlayerPaymentMethodData> saved = tx.savePaymentMethod(*method.model);
  return saved.ok() ? std::nullopt : std::optional<boxpp::ServiceError>(boxpp::asServiceError(boxpp::errorOf(saved)));
}

std::optional<boxpp::ServiceError> saveCard(BillingTx& tx, const billing_api::PlayerId& player, const PayplaceInvoiceAttributes& attributes) noexcept
{
  const std::optional<std::string> rawMask =
    attributes.payload() && attributes.payload()->payment_card() ? attributes.payload()->payment_card()->mask() : std::nullopt;

  if (!rawMask)
  {
    spdlog::error("[payplace] no card mask found in PayplaceCard deposit webhook for player: {}", player.value());
    return std::nullopt;
  }

  const std::string cardAccount = getCardAccount(*rawMask);
  if (cardAccount.empty())
  {
    spdlog::error("[payplace] failed to normalize card mask for player: {}", player.value());
    return std::nullopt;
  }

  if (const std::optional<boxpp::ServiceError> failed = saveAccount(tx, billing_api::PspId::PayplaceCard, player, cardAccount))
  {
    return failed;
  }

  // KycAmlMysqlImpl::findByCardMask (KycAmlMysqlImpl.cpp:15-29): the first verified card with this prefix and suffix.
  const boxpp::StorageResult<std::vector<KycCardData>> kycCards = tx.getKycCards(player);
  if (!kycCards.ok())
  {
    return boxpp::asServiceError(boxpp::errorOf(kycCards));
  }

  for (const KycCardData& card : *kycCards.value)
  {
    if (card.card_mask() && cardMaskMatches(card.card_mask()->value(), getMaskPrefix(cardAccount), getMaskSuffix(cardAccount)))
    {
      if (!card.iban_mask())
      {
        break;
      }

      return saveAccount(tx, billing_api::PspId::PayplaceIban, player, std::string(card.iban_mask()->value()));
    }
  }

  spdlog::warn("[payplace] no KYC record found for card mask: {}, player: {}", cardAccount, player.value());
  return std::nullopt;
}

std::optional<boxpp::ServiceError> saveIban(BillingTx& tx, const billing_api::PlayerId& player, const PayplaceInvoiceAttributes& attributes) noexcept
{
  if (!attributes.payload())
  {
    spdlog::error("[payplace] no payload found in PayplaceIban deposit webhook for player: {}", player.value());
    return std::nullopt;
  }

  // The IBAN in the purpose text first: some banks put a technical account in sender_iban (PayplacePp.cpp:876-890).
  const std::string purpose     = attributes.payload()->platpurpose().value_or("");
  const std::string fromPurpose = purpose.empty() ? std::string() : getIbanInPurpose(purpose);
  if (fromPurpose.empty() && !attributes.payload()->sender_iban())
  {
    spdlog::error("[payplace] no sender_iban found in PayplaceIban deposit webhook for player: {}", player.value());
    return std::nullopt;
  }

  const std::string iban = fromPurpose.empty() ? attributes.payload()->sender_iban().value_or("") : fromPurpose;
  if (!isUkrainianIban(iban))
  {
    spdlog::error("[payplace] invalid IBAN format for player: {}, iban length: {}", player.value(), iban.size());
    return std::nullopt;
  }

  // The full IBAN, so a withdrawal matches it exactly; billing masks it wherever it shows it (PayplacePp.cpp:903-905).
  if (const std::optional<boxpp::ServiceError> failed = saveAccount(tx, billing_api::PspId::PayplaceIban, player, iban))
  {
    return failed;
  }

  // KycAmlMysqlImpl::findByIbanMask (KycAmlMysqlImpl.cpp:31-42).
  const std::string maskedIban                                  = getMaskedIban(iban);
  const boxpp::StorageResult<std::vector<KycCardData>> kycCards = tx.getKycCards(player);
  if (!kycCards.ok())
  {
    return boxpp::asServiceError(boxpp::errorOf(kycCards));
  }

  for (const KycCardData& card : *kycCards.value)
  {
    if (card.iban_mask() && card.iban_mask()->value() == maskedIban)
    {
      // A KYC row without a card is normal: nothing to link.
      return card.card_mask() ? saveAccount(tx, billing_api::PspId::PayplaceCard, player, std::string(card.card_mask()->value())) : std::nullopt;
    }
  }

  spdlog::warn("[payplace] no KYC record found for IBAN mask: {}, player: {}", maskedIban, player.value());
  return std::nullopt;
}

} // namespace

std::optional<boxpp::ServiceError>
saveApprovedAccount(BillingTx& tx, billing_api::PspId psp, const billing_api::PlayerId& player, const PayplaceInvoiceAttributes& attributes) noexcept
{
  if (psp == billing_api::PspId::PayplaceCard)
  {
    return saveCard(tx, player, attributes);
  }

  if (psp == billing_api::PspId::PayplaceIban)
  {
    return saveIban(tx, player, attributes);
  }

  return std::nullopt;
}

std::string getCardAccount(std::string_view payplaceMask) noexcept
{
  const std::string normalizedCardMask = getNormalizedCardMask(payplaceMask);
  if (normalizedCardMask.find('+') == std::string::npos && normalizedCardMask.size() > 10 && onlyDigits(normalizedCardMask))
  {
    return std::string(boxpp::slice(normalizedCardMask, 0, 6)) + "+" + std::string(boxpp::slice(normalizedCardMask, normalizedCardMask.size() - 4));
  }

  return normalizedCardMask;
}

bool isUkrainianIban(std::string_view iban) noexcept
{
  return iban.size() >= 12 && boxpp::slice(iban, 0, 2) == "UA" && onlyDigits(boxpp::slice(iban, 2));
}

} // namespace billing::psps::payplace
