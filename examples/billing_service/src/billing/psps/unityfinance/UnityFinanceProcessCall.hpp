#pragma once

#include "generated/cpp/models/psps/UnityFinanceRedirect.hpp"
#include "generated/cpp/models/psps/UnityFinanceSettings.hpp"

#include <map>
#include <memory>
#include <string>

#include <boxpp/client/HttpTransport.hpp>
#include <boxpp/service/ServiceResult.hpp>

namespace billing::psps::unityfinance
{

/// The multipart body today's code sends (UnityFinancePp.cpp:472-478): for each field in key order,
/// "--<boundary>\r\nContent-Disposition: form-data; name=\"<key>\"\r\n\r\n<value>\r\n". TODO(billing): no
/// closing "--<boundary>--" line (bug 12); kept, as UnityFinance accepts it today.
std::string processBody(const std::map<std::string, std::string>& fields, const std::string& boundary) noexcept;

/// UnityFinance's process call (requestRedirectUrl, UnityFinancePp.cpp:458-525): POSTs the signed fields to
/// base_url as multipart/form-data and expects 302 Found with a Location. Any other answer, or none, is a
/// boxpp::ServiceError, Internal DepositPreparationFailed: today's code throws then, and the core writes the failed row.
/// TODO(boxpp): the generated client can't send a multipart body nor read a header (UnityFinanceApi.yaml), so
/// the call goes through the transport here.
boxpp::ServiceResult<UnityFinanceRedirect> requestRedirectUrl(const std::shared_ptr<boxpp::HttpTransport>& transport,
                                                              const UnityFinanceSettings& settings,
                                                              const std::map<std::string, std::string>& fields) noexcept;

} // namespace billing::psps::unityfinance
