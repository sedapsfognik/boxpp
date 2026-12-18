#include "billing/ledger/LedgerVerdicts.hpp"

#include "generated/cpp/enums/PostingResultConversions.hpp"

#include <optional>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/outbox/Deliveries.hpp>

namespace billing::ledger
{

boxpp::Delivery LedgerVerdicts::getVerdictOf(const std::vector<Receipt>& answer) const noexcept
{
  // A batch of one: its only Receipt.
  const Receipt* const receipt = boxpp::firstOf(answer);
  if (!receipt)
  {
    return boxpp::retry("the ledger answered no receipt");
  }

  const billing_api::PostingResult result = receipt->result();
  const std::optional<std::string> error  = receipt->error() ? std::optional<std::string>(std::string(receipt->error()->value())) : std::nullopt;
  if (result == billing_api::PostingResult::Posted || result == billing_api::PostingResult::AlreadyPosted ||
      result == billing_api::PostingResult::NothingToPost)
  {
    return boxpp::delivered();
  }

  if (result == billing_api::PostingResult::Unavailable || result == billing_api::PostingResult::RetryTransaction)
  {
    return boxpp::retry(error.value_or(billing_api::toStringStd(result)));
  }

  return boxpp::refused(error.value_or(billing_api::toStringStd(result)));
}

} // namespace billing::ledger
