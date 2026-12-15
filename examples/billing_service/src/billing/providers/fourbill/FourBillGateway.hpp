#pragma once

#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/providers/FourBillAuth.hpp"
#include "generated/cpp/models/providers/FourBillCreateDepositRequest.hpp"
#include "generated/cpp/models/providers/FourBillCreateDepositResponse.hpp"
#include "generated/cpp/models/providers/FourBillCreatePayoutRequest.hpp"
#include "generated/cpp/models/providers/FourBillCreatePayoutResponse.hpp"
#include "generated/cpp/models/providers/FourBillFindResponse.hpp"
#include "generated/cpp/models/providers/FourBillMethodSettings.hpp"
#include "generated/cpp/models/providers/FourBillSettings.hpp"

#include <memory>
#include <optional>

#include <boxpp/client/ClientResult.hpp>
#include <boxpp/client/HttpTransport.hpp>
#include <boxpp/types/Uuid.hpp>

namespace billing_api
{
class FourBillApiApiClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::providers::fourbill
{

/// One 4bill method (Pix or Mercado Pago, by its PspId) and the calls billing makes to it: its
/// settings, its credentials, and 4bill's generated client on FourBillTransport (today's FourBillPp, the
/// base both methods share: the three calls and the auth object).
class FourBillGateway
{
public:
  /// `method` is FourBillPix or FourBillMercadoPago: its block of `settings` is the one used.
  FourBillGateway(const std::shared_ptr<boxpp::HttpTransport>& shared, FourBillSettings settings, billing_api::PspId method) noexcept;

  billing_api::PspId method() const noexcept;
  const FourBillSettings& settings() const noexcept;
  /// pix for FourBillPix, mercado_pago for FourBillMercadoPago.
  const FourBillMethodSettings& methodSettings() const noexcept;

  /// A new auth object, its key the time now. std::nullopt only when OpenSSL fails.
  std::optional<FourBillAuth> auth() const noexcept;

  /// POST /transaction/create, as it is.
  boxpp::ClientResult<FourBillCreateDepositResponse> createDeposit(const FourBillCreateDepositRequest::Fields& request) const noexcept;

  /// POST /transaction/pay, as it is.
  boxpp::ClientResult<FourBillCreatePayoutResponse> createPayout(const FourBillCreatePayoutRequest::Fields& request) const noexcept;

  /// POST /transaction/find for our uuid, the way today's findTransaction does it: a failed call is logged
  /// and std::nullopt, a refusal in a readable answer is logged and the answer returned all the same.
  /// TODO(billing): today's find swallows every error and returns what it parsed, so a refusal that carries
  /// a `response` is processed as if valid (bug 9); kept. A non-200's body is lost here (TODO(boxpp):
  /// ClientResult keeps the raw body of an undeclared status), so it reads as "no response", as a non-JSON
  /// answer does today.
  std::optional<FourBillFindResponse> findTransaction(const boxpp::Uuid& transactionUuid) const noexcept;

private:
  FourBillSettings settings_;
  billing_api::PspId method_;
  std::shared_ptr<billing_api::FourBillApiApiClient> client_;
};

} // namespace billing::providers::fourbill
