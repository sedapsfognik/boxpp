#include "logic/operations/payments/PlannerInput.hpp"

namespace ledger::operations::payments
{

std::string getPlannerInput(std::initializer_list<std::string> parts) noexcept
{
  std::string input;
  for (const std::string& part : parts)
  {
    input += part + ";";
  }

  return input;
}

} // namespace ledger::operations::payments
