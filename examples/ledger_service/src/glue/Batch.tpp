#pragma once

#include "src/glue/Receipts.hpp"

namespace ledger_service
{

template<typename Model>
std::vector<Receipt> postEach(const std::vector<std::shared_ptr<Model>>& items, Receipt (*postItem)(const Model& item) noexcept) noexcept
{
  std::vector<Receipt> receipts;
  receipts.reserve(items.size());
  for (const std::shared_ptr<Model>& item : items)
  {
    receipts.push_back(item ? postItem(*item) : refusedReceipt(ledger::PostingResult::Invalid, "an empty item"));
  }
  return receipts;
}

} // namespace ledger_service
