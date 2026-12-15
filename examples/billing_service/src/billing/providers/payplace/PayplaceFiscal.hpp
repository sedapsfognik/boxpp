#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/MoneyType.hpp"
#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/providers/PayplaceFiscalFunds.hpp"
#include "generated/cpp/models/providers/PayplaceFiscalReceipt.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace billing::providers::payplace
{

// Payplace's fiscal receipts (today's push of engine::api::fiscal::FiscalReceiptRequest to RabbitMQ
// rabbitmq.fiscal_processor_service_requests_queue, DepositAPI.cpp:1794-1813, WithdrawalAPI.cpp:2157-2170).

/// An amount as today's engine Funds JSON: money type, currency, its symbol, minor units (Funds.cpp:122-128).
PayplaceFiscalFunds fiscalFunds(billing_api::MoneyType moneyType, billing_api::Currency currency, std::int64_t cents) noexcept;

/// A currency's symbol as today's CurrencyTools::currencyToSymbol (engine Currency.cpp:66-76).
std::string currencySymbol(billing_api::Currency currency) noexcept;

/// Asks for the receipt in the caller's transaction (events::fiscalReceiptRequested).
/// TODO(billing): review — changed from today: today a failed push is only logged CRITICAL and the payment
/// goes on; here the receipt is an outbox row of the same transaction, so it is never lost.
std::optional<BillingFailure> requestFiscalReceipt(BillingTx& tx, const BillingSettings& settings, const PayplaceFiscalReceipt& receipt) noexcept;

} // namespace billing::providers::payplace
