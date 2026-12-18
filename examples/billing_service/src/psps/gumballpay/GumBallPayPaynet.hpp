#pragma once

#include "generated/cpp/models/psps/GumBallPaySettings.hpp"

#include <map>
#include <string>

#include <boxpp/client/HttpClientResponse.hpp>
#include <boxpp/service/ServiceResult.hpp>

#include <string_view>

class BillingService;

namespace billing::psps::gumballpay
{

// Paynet API v2 on the wire: requests are forms, sent as multipart/form-data (one part per field, in the
// map's order), answers are `key=value&…` text. The client generator writes neither: this is GumBallPayApi's
// spec called by hand. TODO(boxpp): form:: encoding.

/// The multipart boundary every Paynet request uses.
inline constexpr std::string_view multipartBoundary = "----billing-gumballpay-5f0c3e9a1d7b4e26";

/// The one call to Paynet: `fields` as multipart/form-data to <base_url>/<operation>/group/<group_id>. A
/// boxpp::ServiceError only when nothing answered; the caller judges the status (TLS verification on, as today).
boxpp::ServiceResult<boxpp::HttpClientResponse> postForm(const BillingService& billing,
                                                         const GumBallPaySettings& settings,
                                                         std::string_view operation,
                                                         const std::map<std::string, std::string>& fields) noexcept;

/// `fields` as a multipart/form-data body: each a part with its Content-Disposition, then the closing
/// boundary (today's swagger client's MultipartFormData).
std::string getMultipartBody(const std::map<std::string, std::string>& fields, std::string_view boundary) noexcept;

/// An answer's fields as today's parseGumBallPayResponse reads them (GumBallPayPp.cpp:269-294): every
/// whitespace character removed from the whole text, split on '&', each pair at its first '='; values are not
/// percent-decoded. A pair without '=' is DepositFailToParseStatusResponse, naming the pair.
/// TODO(billing): whitespace inside values is lost and values stay encoded (bug #9); kept.
boxpp::ServiceResult<std::map<std::string, std::string>> parseAnswer(std::string_view text) noexcept;

/// The answer's keys as its model's fields: Paynet's '-' as '_' (paynet-order-id → paynet_order_id).
/// TODO(boxpp): wire names.
std::map<std::string, std::string> getModelKeys(const std::map<std::string, std::string>& answer) noexcept;

/// The answer as a JSON object, keys sorted, as today's code stores it (json_t of the parsed map, dump()).
std::string answerJson(const std::map<std::string, std::string>& answer) noexcept;

} // namespace billing::psps::gumballpay
