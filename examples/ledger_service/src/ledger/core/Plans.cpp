#include "ledger/core/Plans.hpp"

#include "PlanValidator.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/TextForPeople.hpp"

#include <utility>

namespace ledger
{

Plan rejected(const std::string& why) noexcept
{
  return expectValid(PlanValidator::create({.reject = asRefusal(why)}), "a rejecting plan");
}

Plan planned(std::vector<TransferLine> transfers, std::vector<Account> closeAfter) noexcept
{
  return expectValid(PlanValidator::create({
                       .transfers   = std::move(transfers),
                       .close_after = std::move(closeAfter),
                     }),
                     "a plan");
}

} // namespace ledger
