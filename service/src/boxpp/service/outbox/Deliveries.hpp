#pragma once

// boxpp::Delivery, made: the verdicts on one attempt at an at-least-once call (docs/proposals/OUTBOX.md).
//
// A Delivery (service/spec/models/Delivery.yaml) is a type and an optional reason. boxpp makes the
// default one from the HTTP status of the answer (deliveryOf); a service's getVerdictOf(answer), for an
// endpoint whose 2xx carries refusals (a 207), returns one of the builders below.

#include "generated/cpp/boxpp/Delivery.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace boxpp
{

/// Done: the call is never sent again.
Delivery delivered() noexcept;

/// Not done, worth another attempt: the call is sent again after its backoff.
Delivery retry(const std::string& reason) noexcept;

/// Refused by the receiver: the call is never sent again, and the service's onRefused runs.
Delivery refused(const std::string& reason) noexcept;

/// The default verdict on an answer with `status` (0: none, the transport's failure) and `error` (the
/// client's): a 2xx is delivered; no answer, a 5xx, a 408 (a timeout) or a 429 (too many requests) is
/// retried, and so is a 401 or a 403: the credential is the client's settings', applied at send time, so a
/// call made while a key is wrong or being rotated goes through once it is right. Any other status (a
/// 4xx: the receiver refuses the call itself) is refused.
Delivery deliveryOf(std::int32_t status, const std::optional<std::string>& error) noexcept;

/// The verdict as a log line: "Retry: the ledger: HTTP 503".
std::string deliveryText(const Delivery& delivery) noexcept;

} // namespace boxpp
