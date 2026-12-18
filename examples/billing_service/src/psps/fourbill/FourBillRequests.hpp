#pragma once

#include "generated/cpp/models/psps/FourBillPayeeName.hpp"
#include "generated/cpp/models/psps/FourBillPayoutFields.hpp"
#include "generated/cpp/types/LanguageCode.hpp"

#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/ServiceResult.hpp>

#include <string_view>

namespace billing::psps::fourbill
{

// The parts of 4bill's requests that take a rule (FourBillPp.cpp:33-229).

/// A webhook URL setting with our uuid in it: today's boost::format(setting) % uuid, its `%1%` replaced.
std::string withUuid(std::string_view urlFormat, std::string_view transactionUuid) noexcept;

/// The deposit page's locale: the player's language when 4bill's page has it, else "en"
/// (BasePp.cpp:107-111). TODO(billing): Mercado Pago's players in Spanish get English (nuance 16); kept.
std::string getLocaleFor(const std::optional<billing_api::LanguageCode>& language, const std::vector<billing_api::LanguageCode>& available) noexcept;

/// A card holder's name at its first space ("Maria de la Cruz" → Maria / de la Cruz); std::nullopt when it
/// has none.
std::optional<FourBillPayeeName> getPayeeName(std::string_view cardHolderName) noexcept;

/// A payout's `fields` (FourBillPp.cpp:136-176), from the withdrawal's request as kept (an absent value is
/// empty, as today's getWithdrawalParametersV2 reads it): a pix key makes it a Pix payout (pix_key, tax_id =
/// the key, tax_id_country BRA), else tax_id is the document id and the e-mail goes along; phone and cbuCvu
/// when given; the card holder's name split at its first space. A name without a space is a 400
/// DepositInsufficientData "Invalid full name provided", as today.
boxpp::ServiceResult<FourBillPayoutFields> getPayoutFields(const std::string& pix,
                                                           const std::string& documentId,
                                                           const std::string& email,
                                                           const std::string& phone,
                                                           const std::string& cbuCvu,
                                                           const std::string& cardHolderName) noexcept;

} // namespace billing::psps::fourbill
