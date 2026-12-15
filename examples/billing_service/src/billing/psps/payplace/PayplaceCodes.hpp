#pragma once

#include "generated/cpp/enums/PaymentResolution.hpp"
#include "generated/cpp/enums/PayplaceFailureReason.hpp"
#include "generated/cpp/enums/PayplacePaymentNetwork.hpp"
#include "generated/cpp/enums/PayplaceResolution.hpp"
#include "generated/cpp/enums/PayplaceService.hpp"
#include "generated/cpp/enums/PayplaceTrxStatus.hpp"

#include <optional>
#include <string>

#include <string_view>

namespace billing::psps::payplace
{

// Payplace's codes as it writes them, read leniently: a string never fails a callback, an unknown one is
// no value (today's *Tools::fromString answered the enum's Invalid), or Unknown where today's had one. Only the
// exact wire string counts.

/// An invoice's status (today's PayplaceTrxStatusTools::fromString, PayplaceTrxStatus.cpp:9-57); std::nullopt
/// for a missing or unknown one.
std::optional<billing_api::PayplaceTrxStatus> statusOf(const std::optional<std::string>& text) noexcept;

/// An invoice's resolution (today's PayplaceResolutionStatusTools::fromString, Resolution.cpp:9-141);
/// std::nullopt for a missing or unknown one.
std::optional<billing_api::PayplaceResolution> resolutionOf(const std::optional<std::string>& text) noexcept;

/// Billing's PaymentResolution of a Payplace resolution (today's toPaymentResolution, Resolution.cpp:158-225).
billing_api::PaymentResolution paymentResolutionOf(billing_api::PayplaceResolution resolution) noexcept;

/// What a row stores: the PaymentResolution of a known resolution, nothing for an unknown one
/// (PayplacePp.cpp:504-507).
std::optional<billing_api::PaymentResolution> storedResolutionOf(const std::optional<std::string>& text) noexcept;

/// A failure reason: empty or null is Invalid, an unknown string Unknown (FailureReason.cpp:25-45).
billing_api::PayplaceFailureReason failureReasonOf(const std::optional<std::string>& text) noexcept;

/// A service id (today's PayplaceServiceTools::fromString, Service.cpp:9-33); std::nullopt when unknown.
std::optional<billing_api::PayplaceService> serviceOf(std::string_view text) noexcept;

/// A card network, case-insensitively (visa, mastercard); Unknown otherwise (PlayerData.cpp:2565-2575).
billing_api::PayplacePaymentNetwork networkOf(const std::optional<std::string>& text) noexcept;

} // namespace billing::psps::payplace
