#include "ledger/engine/detail/IdText.hpp"

namespace ledger
{

std::string idText(const JournalEntryId& id) noexcept
{
  return std::to_string(id.value());
}

std::string idText(const AccountId& id) noexcept
{
  return std::to_string(id.value());
}

} // namespace ledger
