#include "billing/transactions/TransactionViews.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/providers/payplace/PayplaceCodes.hpp"
#include "billing/transactions/RiskComment.hpp"
#include "generated/cpp/enums/PayplaceFailureReasonConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/TransactionViewValidator.hpp"

#include <nlohmann/json.hpp>

namespace billing::transactions
{

namespace
{

using json = nlohmann::json;

bool isPayplace(billing_api::PspId provider) noexcept
{
  return provider == billing_api::PspId::PayplaceIban || provider == billing_api::PspId::PayplaceCard || provider == billing_api::PspId::PayplaceAppleGooglePay;
}

} // namespace

std::optional<std::uint32_t> payplaceFailureReasonId(const PaymentTransactionData& row) noexcept
{
  if (!isPayplace(row.psp_id()) || !row.payment_provider_response() || row.payment_provider_response()->value().empty())
  {
    return std::nullopt;
  }
  const json stored = json::parse(std::string(row.payment_provider_response()->value()), nullptr, false);
  if (stored.is_discarded() || !stored.is_object())
  {
    return std::nullopt;
  }
  const auto data = stored.find("data");
  if (data == stored.end() || !data->is_object())
  {
    return std::nullopt;
  }
  const auto attributes = data->find("attributes");
  if (attributes == data->end())
  {
    return std::nullopt;
  }
  // TODO(billing): review — changed from today: a failure_reason that isn't a string (or attributes that aren't an
  // object) threw in today's value() (a 500, GE:600-603); here it reads as no reason (Invalid).
  const auto reason                     = attributes->is_object() ? attributes->find("failure_reason") : attributes->end();
  const bool hasText                    = attributes->is_object() && reason != attributes->end() && reason->is_string();
  const std::optional<std::string> text = hasText ? std::optional<std::string>(*reason->get_ptr<const std::string*>()) : std::nullopt;
  return static_cast<std::uint32_t>(billing_api::toInt(providers::payplace::failureReasonOf(text)));
}

TransactionView transactionView(const PaymentTransactionData& row, bool withFailureReason) noexcept
{
  const std::optional<std::string> riskComment =
    row.payment_provider_response() ? riskReviewComment(std::string(row.payment_provider_response()->value())) : std::nullopt;
  return expectValid(TransactionViewValidator::create(TransactionView::Fields{
                       .uuid              = row.uuid(),
                       .psp_id            = row.psp_id(),
                       .payment_provider  = billing_api::toStringStd(row.psp_id()),
                       .money_type_id     = row.money_type_id(),
                       .currency_id       = row.currency_id(),
                       .amount            = row.amount(),
                       .fee               = row.fee(),
                       .type_id           = row.type_id(),
                       .resolution_id     = row.resolution_id(),
                       .date              = row.created_at(),
                       .risk_comment      = riskComment,
                       .failure_reason_id = withFailureReason ? payplaceFailureReasonId(row) : std::nullopt,
                       .bonuses           = {},
                     }),
                     "TransactionView");
}

} // namespace billing::transactions
