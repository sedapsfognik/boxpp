#pragma once

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include <string_view>

namespace billing::providers::payplace
{

// The parts of a Payplace document no model can name, read by hand. TODO(boxpp): wire names: the keys
// payment-service and payout-service (a '-') and a payout's attributes.fields (a field can't be named
// `fields`).

/// data.relationships.<relationship>.data.id when it is a string (the callback's service id).
/// TODO(billing): review — changed from today: a missing level threw (.at()) and answered 500; here it is
/// std::nullopt, which the webhook answers 400. Today: DepositAPI.cpp:1717-1721, WithdrawalAPI.cpp:2103-2107.
std::optional<std::string> relationshipId(const nlohmann::json& document, std::string_view relationship) noexcept;

/// data.attributes.fields.card_number when it is a string (a payout's card, masked by Payplace).
std::optional<std::string> payoutCardNumber(const nlohmann::json& document) noexcept;

/// data.attributes.<name> of a stored document when it is there and not null, std::nullopt otherwise (PRM
/// approval reads rrn and approval_code back from the stored callback or GET answer, PayplacePp.cpp:113-140).
std::optional<nlohmann::json> storedAttribute(const nlohmann::json& document, std::string_view name) noexcept;

} // namespace billing::providers::payplace
