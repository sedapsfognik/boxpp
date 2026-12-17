#pragma once

#include "generated/cpp/models/psps/InterkassaRedirect.hpp"
#include "generated/cpp/models/psps/InterkassaSettings.hpp"
#include "generated/cpp/models/psps/InterkassaWithdrawAnswer.hpp"

#include <map>
#include <memory>
#include <string>

#include <boxpp/client/HttpTransport.hpp>
#include <boxpp/service/ServiceResult.hpp>

namespace billing::psps::interkassa
{

// Interkassa's two form-urlencoded POSTs, which the generated client can't send (TODO(boxpp): form::
// encoding; protocol/spec/clients/InterkassaApi.yaml): through the transport, their answers read with the
// spec's models.

/// SCI's payment form request (requestRedirectUrl, InterkassaP2PPp.cpp:610-664): POSTs the signed fields to
/// deposit_api_address itself and reads the form's action. Every failure is Internal
/// DepositPreparationFailed, as today's code throws then (the core writes the failed row).
/// TODO(billing): TLS verification is off for this call today (bug B25); boxpp's transport verifies.
boxpp::ServiceResult<InterkassaRedirect> requestPaymentForm(const std::shared_ptr<boxpp::HttpTransport>& transport,
                                                            const InterkassaSettings& settings,
                                                            const std::map<std::string, std::string>& fields) noexcept;

/// The payout, POST <withdrawal_api_address>/v1/withdraw (requestInterkassaWithdrawal, the generated client of
/// today): `form` as the wire names it, `headers` the checkout's (withdrawApiHeaders). A failure is the text
/// today's code appends after "withdrawal request failed: ".
boxpp::ServiceResult<InterkassaWithdrawAnswer> postWithdrawal(const std::shared_ptr<boxpp::HttpTransport>& transport,
                                                              const InterkassaSettings& settings,
                                                              const std::map<std::string, std::string>& form,
                                                              const std::map<std::string, std::string>& headers) noexcept;

} // namespace billing::psps::interkassa
