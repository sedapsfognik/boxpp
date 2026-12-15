#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

#include <optional>

#include <boxpp/service/http/HttpRequest.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::monofop
{

/// Monobank's invoice-status webhook for a MonoFop deposit (today's processCastaPayMonoFopDepositWebhook and
/// MonoFopPp::processDepositWebhook, DepositAPI.cpp:1316-1383, MonoFopPp.cpp:63-270): checks X-Sign over the
/// body as received, finds the deposit by the uuid at the end of `destination`, checks the status order, and
/// appends the status's row; `success` credits the amount the player requested. Nothing on success; a
/// BadRequest for what today answered 400, Internal for today's 500s.
std::optional<BillingFailure> depositWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept;

} // namespace billing::providers::monofop
