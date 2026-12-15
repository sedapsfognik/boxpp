#pragma once

#include "generated/cpp/enums/PspId.hpp"

#include <boxpp/service/http/HttpRequest.hpp>

namespace billing_service
{

// A provider's webhook as its endpoint's answer: the integration of `psp` (billing::Billing::integration)
// receives the request as received (PspIntegration::receiveDepositWebhook / receiveWithdrawalWebhook: the
// provider's signature first, then the webhook). std::nullopt answers 200, a failure answerFailure()'s
// status. No integration for `psp` is a bug in the handler: it answers 503.

template<typename Result>
Result receiveDepositWebhook(billing_api::PspId psp, const boxpp::HttpRequest& request) noexcept;

template<typename Result>
Result receiveWithdrawalWebhook(billing_api::PspId psp, const boxpp::HttpRequest& request) noexcept;

} // namespace billing_service

#include "src/glue/ReceiveWebhook.tpp"
