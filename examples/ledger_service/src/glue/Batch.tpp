#pragma once

#include "src/glue/Receipts.hpp"

namespace ledger_service
{

template<typename Model>
std::vector<Receipt> each(const std::vector<std::shared_ptr<Model>>& items, Receipt (*post)(const Model& item) noexcept) noexcept
{
  std::vector<Receipt> receipts;
  receipts.reserve(items.size());
  for (const std::shared_ptr<Model>& item : items)
  {
    receipts.push_back(item ? post(*item) : refused(ledger::PostingResult::Invalid, "an empty item"));
  }
  return receipts;
}

} // namespace ledger_service
