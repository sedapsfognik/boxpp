#pragma once

#include <string>

namespace billing::providers::fourbill
{

// 4bill's key `fields` (the payer's data in a deposit, a payout and a found transaction) is a name no model
// field may have (every model has fields()), so the models call it `payer`. These rename it between a
// model's JSON and 4bill's. TODO(boxpp): wire names: a field's JSON key apart from its C++ name.
// Text that isn't a JSON object comes back as it is.

/// A request model's JSON as 4bill reads it: the top-level `payer` becomes `fields`.
std::string requestToWire(const std::string& modelJson) noexcept;

/// 4bill's answer as the response model reads it: `response.fields` becomes `response.payer`.
std::string answerFromWire(const std::string& wireJson) noexcept;

/// The reverse, for a stored answer: `response.payer` becomes `response.fields` again.
std::string answerToWire(const std::string& modelJson) noexcept;

} // namespace billing::providers::fourbill
