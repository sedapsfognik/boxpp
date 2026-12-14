#pragma once

#include <string>

#include <string_view>

namespace billing::providers::payplace
{

// What an IBAN deposit's purpose text (payload.platpurpose) says about the payer (today's PayplaceUtils.cpp).

/// The first "UA" followed by 27 digits (today's regex UA\d{27}, PayplaceUtils.cpp:47-52); empty when none.
/// TODO(billing): the first IBAN in the text is taken as the payer's, though it may be ours (bug B29); kept.
std::string ibanInPurpose(std::string_view purpose) noexcept;

/// The first standalone run of exactly 10 digits (a Ukrainian tax id; today's regex
/// (?:^|\D)(\d{10})(?:\D|$), PayplaceUtils.cpp:40-45); empty when none.
std::string taxIdInPurpose(std::string_view purpose) noexcept;

/// The payer's name for a comment (today's extractFullNameFromPaymentPurpose, PayplaceUtils.cpp:10-38): the
/// text between "Платник " and "ІПН ", else the text before the first '/', else `storedName` when the
/// text contains it, else empty. TODO(billing): today's header says case-insensitive, the code isn't
/// (bug B27); kept.
std::string fullNameInPurpose(std::string_view purpose, std::string_view storedName) noexcept;

/// The text without its leading and trailing ASCII whitespace (boost::trim).
std::string trimmed(std::string_view text) noexcept;

} // namespace billing::providers::payplace
