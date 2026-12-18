#pragma once

#include <optional>
#include <string>

namespace billing::transactions
{

/// The Risk Manager's comment a row's stored response carries (today's extractRiskReviewComment,
/// api/include/api/utils/RiskReviewUtils.h:29-79): the response is a JSON object (or an array of one object)
/// whose `stage` is "risk_manager_review"; its non-empty `comment`, else the `text` of its last object entry
/// that has one. std::nullopt otherwise.
std::optional<std::string> getRiskReviewComment(const std::string& response) noexcept;

} // namespace billing::transactions
