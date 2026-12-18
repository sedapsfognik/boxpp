#pragma once

#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/models/account/KycPersonalData.hpp"
#include "generated/cpp/models/psps/PayplaceInvoiceAttributes.hpp"
#include "generated/cpp/models/psps/PayplaceMatch.hpp"
#include "generated/cpp/models/storage/KycCardData.hpp"

#include <optional>
#include <vector>

#include <boxpp/service/ServiceResult.hpp>

#include <string_view>

namespace billing::psps::payplace
{

// Today's ownership checks of a paid Payplace deposit (PlayerData.cpp:2452-2650): whether the payer is the
// player, by the KYC data account_service keeps. A mismatch holds the deposit for a PRM (rows 56-58).
// TODO(account_service): today's KYC JSON keeps the tax id under document_id; KycPersonalData.document_id
// must be it.

/// The customer of the callback (included[0]) against KYC (checkPersonDataMatch, PlayerData.cpp:2452-2494):
/// names equal ignoring ASCII case, or the callback's empty; tax ids equal, or the callback's empty.
/// Internal (DepositInsufficientData, "internal error") without KYC data, as today.
/// TODO(billing): boost::to_lower_copy leaves Cyrillic as is, so a case-only difference in a Ukrainian name
/// is a mismatch (bug B28); kept.
boxpp::ServiceResult<PayplaceMatch>
getPersonMatch(const std::optional<KycPersonalData>& kyc, std::string_view callbackName, std::string_view callbackTaxId) noexcept;

/// The paid card's mask against the player's verified cards (checkCardDataMatch, PlayerData.cpp:2496-2578).
PayplaceMatch getCardMatch(const PayplaceInvoiceAttributes& attributes, const std::vector<KycCardData>& verifiedCards) noexcept;

/// The row a check holds the deposit as, std::nullopt when it matched.
std::optional<billing_api::TransactionType> getHeldAs(const PayplaceMatch& match) noexcept;

/// An IBAN transfer's payer against KYC (checkAccountDataMatch, PlayerData.cpp:2580-2650): the payer's tax id
/// (sender_identifycode), else the 10-digit number in the purpose text.
PayplaceMatch getAccountMatch(const std::optional<KycPersonalData>& kyc, const PayplaceInvoiceAttributes& attributes) noexcept;

} // namespace billing::psps::payplace
