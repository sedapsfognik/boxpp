#include "ledger/core/Plans.hpp"

#include "PlanValidator.hpp"
#include "ledger/core/Certain.hpp"
#include "ledger/core/Words.hpp"

#include <utility>

namespace ledger
{

Plan rejected(const std::string& why) noexcept
{
  return certain(PlanValidator::create({.reject = refusal(why)}), "a rejecting plan");
}

Plan planned(std::vector<TransferLine> transfers, std::vector<Account> closeAfter) noexcept
{
  return certain(PlanValidator::create({
                   .transfers   = std::move(transfers),
                   .close_after = std::move(closeAfter),
                 }),
                 "a plan");
}

} // namespace ledger
