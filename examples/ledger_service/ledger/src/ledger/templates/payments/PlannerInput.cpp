#include "ledger/templates/payments/PlannerInput.hpp"

namespace ledger::templates::payments
{

std::string plannerInput(std::initializer_list<std::string> parts) noexcept
{
  std::string input;
  for (const std::string& part : parts)
  {
    input += part + ";";
  }
  return input;
}

} // namespace ledger::templates::payments
