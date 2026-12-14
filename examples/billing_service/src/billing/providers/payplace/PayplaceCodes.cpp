#include "billing/providers/payplace/PayplaceCodes.hpp"

#include "billing/crypto/Hashing.hpp"
#include "generated/cpp/enums/PayplaceFailureReasonConversions.hpp"
#include "generated/cpp/enums/PayplacePaymentNetworkConversions.hpp"
#include "generated/cpp/enums/PayplaceResolutionConversions.hpp"
#include "generated/cpp/enums/PayplaceServiceConversions.hpp"
#include "generated/cpp/enums/PayplaceTrxStatusConversions.hpp"

#include <boxpp/EnumConversions.hpp>

namespace billing::providers::payplace
{

namespace
{

/// The value whose wire string (its string alias, what toStringStd gives) is exactly `text`: the enums'
/// fromString also reads the C++ names, which Payplace never sends.
template<typename Enum>
std::optional<Enum> wireValueOf(std::string_view text) noexcept
{
  const std::optional<Enum> parsed = boxpp::fromString<Enum>(text);
  if (!parsed || billing_api::toStringStd(*parsed) != text)
  {
    return std::nullopt;
  }
  return parsed;
}

} // namespace

billing_api::PayplaceTrxStatus statusOf(const std::optional<std::string>& text) noexcept
{
  if (!text)
  {
    return billing_api::PayplaceTrxStatus::Invalid;
  }
  const std::optional<billing_api::PayplaceTrxStatus> status = wireValueOf<billing_api::PayplaceTrxStatus>(*text);
  if (!status)
  {
    return billing_api::PayplaceTrxStatus::Invalid;
  }
  // TODO(billing): partially_processed and terminated are missing from today's string maps (bug B3): a payout
  // callback with them answers 400 and a terminated payout is never returned to the player; kept.
  // Today: PayplaceTrxStatus.cpp:9-57, PayplacePp.cpp:1024,1092.
  if (*status == billing_api::PayplaceTrxStatus::PartiallyProcessed || *status == billing_api::PayplaceTrxStatus::Terminated)
  {
    return billing_api::PayplaceTrxStatus::Invalid;
  }
  return *status;
}

billing_api::PayplaceResolution resolutionOf(const std::optional<std::string>& text) noexcept
{
  // TODO(billing): review — changed from today: a null resolution threw (value() on null, bug B17) and
  // answered 500; here it is no resolution. Today: PayplacePp.cpp:504.
  if (!text)
  {
    return billing_api::PayplaceResolution::Invalid;
  }
  return wireValueOf<billing_api::PayplaceResolution>(*text).value_or(billing_api::PayplaceResolution::Invalid);
}

billing_api::PaymentResolution paymentResolutionOf(billing_api::PayplaceResolution resolution) noexcept
{
  switch (resolution)
  {
    case billing_api::PayplaceResolution::Invalid:
      return billing_api::PaymentResolution::Invalid;
    case billing_api::PayplaceResolution::Ok:
      return billing_api::PaymentResolution::Ok;
    case billing_api::PayplaceResolution::AntifraudError:
      return billing_api::PaymentResolution::DeclinedError;
    case billing_api::PayplaceResolution::CardStatusIsRestrictedForProvider:
      return billing_api::PaymentResolution::CardStatusIsRestrictedForProvider;
    case billing_api::PayplaceResolution::ClientAuthFailed:
      return billing_api::PaymentResolution::ClientAuthFailed;
    case billing_api::PayplaceResolution::CustomerIsBlocked:
      return billing_api::PaymentResolution::InvalidAccount;
    case billing_api::PayplaceResolution::CardExpired:
      return billing_api::PaymentResolution::CardExpired;
    case billing_api::PayplaceResolution::DeclinedError:
      return billing_api::PaymentResolution::DeclinedError;
    case billing_api::PayplaceResolution::DuplicatedTransaction:
      return billing_api::PaymentResolution::InvalidRequest;
    case billing_api::PayplaceResolution::Expired:
      return billing_api::PaymentResolution::Expired;
    case billing_api::PayplaceResolution::FunctionalityIsNotPermitted:
      return billing_api::PaymentResolution::FunctionalityIsNotPermitted;
    case billing_api::PayplaceResolution::GatewayInternalError:
      return billing_api::PaymentResolution::GatewayInternalError;
    case billing_api::PayplaceResolution::GeneralFatalError:
      return billing_api::PaymentResolution::ProcessFailed;
    case billing_api::PayplaceResolution::InsufficientFunds:
      return billing_api::PaymentResolution::InsufficientFunds;
    case billing_api::PayplaceResolution::InvalidAmount:
      return billing_api::PaymentResolution::InvalidAmount;
    case billing_api::PayplaceResolution::InvalidCard:
      return billing_api::PaymentResolution::InvalidCard;
    case billing_api::PayplaceResolution::InvalidCardStatus:
      return billing_api::PaymentResolution::InvalidCard;
    case billing_api::PayplaceResolution::InvalidDetails:
      return billing_api::PaymentResolution::InvalidRequest;
    case billing_api::PayplaceResolution::IssuerUnavailable:
      return billing_api::PaymentResolution::IssuerUnavailable;
    case billing_api::PayplaceResolution::LimitViolation:
      return billing_api::PaymentResolution::LimitViolation;
    case billing_api::PayplaceResolution::LostOrStolenCard:
      return billing_api::PaymentResolution::InvalidCard;
    case billing_api::PayplaceResolution::ProcessingError:
      return billing_api::PaymentResolution::ProcessingError;
    case billing_api::PayplaceResolution::ProviderFatalError:
      return billing_api::PaymentResolution::ProviderFatalError;
    case billing_api::PayplaceResolution::RoutingError:
      return billing_api::PaymentResolution::RoutingError;
    case billing_api::PayplaceResolution::Timeout:
      return billing_api::PaymentResolution::Timeout;
    case billing_api::PayplaceResolution::BlockedByFirewall:
      return billing_api::PaymentResolution::DeclinedError;
    case billing_api::PayplaceResolution::Auth3dsRequired:
      return billing_api::PaymentResolution::CardVerificationFailed;
    case billing_api::PayplaceResolution::AuthOtpRequired:
      return billing_api::PaymentResolution::CardVerificationFailed;
    case billing_api::PayplaceResolution::AuthFatalError:
      return billing_api::PaymentResolution::AuthorizeFailed;
    case billing_api::PayplaceResolution::Card3dsEnrolled:
      return billing_api::PaymentResolution::CardVerificationFailed;
    case billing_api::PayplaceResolution::CardBlockedByInvalidPin:
      return billing_api::PaymentResolution::PinTriesLimitWasReached;
    case billing_api::PayplaceResolution::CardLost:
      return billing_api::PaymentResolution::InvalidCard;
    case billing_api::PayplaceResolution::CardNot3dsEnrolled:
      return billing_api::PaymentResolution::CardVerificationFailed;
    case billing_api::PayplaceResolution::CardRestricted:
      return billing_api::PaymentResolution::CardRestricted;
    case billing_api::PayplaceResolution::CardRestrictedByAcquirer:
      return billing_api::PaymentResolution::CardStatusIsRestrictedForProvider;
    case billing_api::PayplaceResolution::InvalidCardType:
      return billing_api::PaymentResolution::InvalidCardType;
    case billing_api::PayplaceResolution::CardVerificationFailed:
      return billing_api::PaymentResolution::CardVerificationFailed;
    case billing_api::PayplaceResolution::GeneralDecline:
      return billing_api::PaymentResolution::GeneralDecline;
    case billing_api::PayplaceResolution::Invalid3dsCode:
      return billing_api::PaymentResolution::CardVerificationFailed;
    case billing_api::PayplaceResolution::InvalidCvv:
      return billing_api::PaymentResolution::InvalidCvv;
    case billing_api::PayplaceResolution::AccessDenied:
      return billing_api::PaymentResolution::InvalidCredentials;
    case billing_api::PayplaceResolution::InvalidCredentials:
      return billing_api::PaymentResolution::InvalidCredentials;
    case billing_api::PayplaceResolution::InvalidPan:
      return billing_api::PaymentResolution::InvalidPan;
    case billing_api::PayplaceResolution::InvalidRequest:
      return billing_api::PaymentResolution::InvalidRequest;
    case billing_api::PayplaceResolution::TransactionNotFound:
      return billing_api::PaymentResolution::InvalidRequest;
    case billing_api::PayplaceResolution::CardIsLost:
      return billing_api::PaymentResolution::InvalidCard;
    case billing_api::PayplaceResolution::CardIsStolen:
      return billing_api::PaymentResolution::InvalidCard;
    case billing_api::PayplaceResolution::CardStatusIsRestricted:
      return billing_api::PaymentResolution::CardRestricted;
    case billing_api::PayplaceResolution::CardUsageFrequencyLimitViolation:
      return billing_api::PaymentResolution::CardUsageFrequencyLimitViolation;
    case billing_api::PayplaceResolution::FatalCardExpired:
      return billing_api::PaymentResolution::CardExpired;
    case billing_api::PayplaceResolution::FatalTimeout:
      return billing_api::PaymentResolution::Timeout;
    case billing_api::PayplaceResolution::IssuerDecline:
      return billing_api::PaymentResolution::IssuerDecline;
    case billing_api::PayplaceResolution::PinTriesLimitWasReached:
      return billing_api::PaymentResolution::PinTriesLimitWasReached;
    case billing_api::PayplaceResolution::ProviderError:
      return billing_api::PaymentResolution::ProviderError;
    case billing_api::PayplaceResolution::FatalIssuerUnavailable:
      return billing_api::PaymentResolution::FatalIssuerUnavailable;
    case billing_api::PayplaceResolution::InvalidAccount:
      return billing_api::PaymentResolution::InvalidAccount;
    case billing_api::PayplaceResolution::InvalidToken:
      return billing_api::PaymentResolution::InvalidCredentials;
    case billing_api::PayplaceResolution::Error:
      return billing_api::PaymentResolution::ProcessFailed;
    case billing_api::PayplaceResolution::InvalidExpireDate:
      return billing_api::PaymentResolution::InvalidExpireDate;
  }
  return billing_api::PaymentResolution::Invalid;
}

std::optional<billing_api::PaymentResolution> storedResolutionOf(const std::optional<std::string>& text) noexcept
{
  const billing_api::PayplaceResolution resolution = resolutionOf(text);
  if (resolution == billing_api::PayplaceResolution::Invalid)
  {
    return std::nullopt;
  }
  return paymentResolutionOf(resolution);
}

billing_api::PayplaceFailureReason failureReasonOf(const std::optional<std::string>& text) noexcept
{
  if (!text || text->empty())
  {
    return billing_api::PayplaceFailureReason::Invalid;
  }
  // "unknown" itself has no wire string: it is Unknown by the fallback, as today.
  return wireValueOf<billing_api::PayplaceFailureReason>(*text).value_or(billing_api::PayplaceFailureReason::Unknown);
}

billing_api::PayplaceService serviceOf(std::string_view text) noexcept
{
  return wireValueOf<billing_api::PayplaceService>(text).value_or(billing_api::PayplaceService::Invalid);
}

billing_api::PayplacePaymentNetwork networkOf(const std::optional<std::string>& text) noexcept
{
  if (!text)
  {
    return billing_api::PayplacePaymentNetwork::Unknown;
  }
  // TODO(billing): boost::to_lower_copy, ASCII only, as crypto::toLower; kept. Today: PlayerData.cpp:2567-2574.
  const std::string lower = crypto::toLower(*text);
  if (lower == "mastercard")
  {
    return billing_api::PayplacePaymentNetwork::Mastercard;
  }
  if (lower == "visa")
  {
    return billing_api::PayplacePaymentNetwork::Visa;
  }
  return billing_api::PayplacePaymentNetwork::Unknown;
}

} // namespace billing::providers::payplace
