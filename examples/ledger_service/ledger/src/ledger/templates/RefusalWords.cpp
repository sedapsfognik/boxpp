#include "ledger/templates/RefusalWords.hpp"

namespace ledger::templates
{

std::string notOneMoneyConfig() noexcept
{
  return "the amounts must be in one money type and currency";
}

std::string notInBonusMoneyConfig() noexcept
{
  return "the amounts must be in the bonus's money type and currency";
}

} // namespace ledger::templates
