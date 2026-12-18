#pragma once

#include "generated/cpp/enums/RiskManagerReviewAction.hpp"
#include "generated/cpp/models/withdrawals/ReviewComment.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::withdrawals
{

// The Risk Manager's review (support bot), as today's WithdrawalAPI.cpp:63-283 reads and stores it.

/// The operation a review's latest comment entry is labelled with: WithdrawalApprovedByRiskManager,
/// WithdrawalRejectedByRiskManager or WithdrawalCancelledByRiskManager.
std::string getReviewOperation(billing_api::RiskManagerReviewAction action) noexcept;

/// REJECTED and CANCELLED need a comment text; APPROVED doesn't.
bool reviewNeedsComment(billing_api::RiskManagerReviewAction action) noexcept;

/// `actor_tg_id` as today's std::stoull reads it: leading blanks and a '+' skipped, the leading digits
/// taken; std::nullopt when there are none or they overflow.
std::optional<std::uint64_t> getActorTgIdOfText(const std::string& text) noexcept;

/// A Telegram manager id from JSON text (`reviewed_by`, an entry's `tg_manager_id`): an unsigned
/// number, a non-negative integer, or text as getActorTgIdOfText reads it; std::nullopt otherwise.
std::optional<std::uint64_t> getTgManagerIdOfJson(const std::string& json) noexcept;

/// A comment (`comment_object`, or `comment`), its JSON text, as today's parseManagerCommentObject: a
/// string is the text; an object with an `entries` array keeps the entries, the last object entry being
/// the latest (its `op` set to `operation`, its `tg_manager_id` normalised); an object without one is
/// one entry of its `text` and `tg_manager_id`. std::nullopt for any other JSON, and for entries without
/// an object among them. A BadRequest when the text the comment carries isn't a string (today a 500).
boxpp::ServiceResult<std::optional<ReviewComment>> parseManagerComment(const std::string& json, const std::string& operation) noexcept;

/// The review envelope stored as the outcome row's response (today's buildRiskManagerReviewResponse):
/// the comment's entries, `stage`, `action`, `source`, `terminal: true` and `actor_tg_id` when known;
/// every object entry without a `tg_manager_id` gets the actor's.
std::string
getReviewEnvelope(billing_api::RiskManagerReviewAction action, const ReviewComment& comment, const std::optional<std::uint64_t>& actorTgId) noexcept;

} // namespace billing::withdrawals
