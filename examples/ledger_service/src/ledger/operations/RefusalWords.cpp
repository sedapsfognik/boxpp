#include "ledger/operations/RefusalWords.hpp"

namespace ledger::operations
{

std::string notOneMoneyConfig() noexcept
{
  return "the amounts must be in one money type and currency";
}

std::string notInBonusMoneyConfig() noexcept
{
  return "the amounts must be in the bonus's money type and currency";
}

} // namespace ledger::operations
