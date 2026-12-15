#pragma once

template<typename Model>
std::vector<Receipt> LedgerService::postEach(const std::vector<std::shared_ptr<Model>>& items,
                                             Receipt (LedgerService::*postItem)(const Model& item) noexcept) noexcept
{
  std::vector<Receipt> receipts;
  receipts.reserve(items.size());
  for (const std::shared_ptr<Model>& item : items)
  {
    receipts.push_back(item ? (this->*postItem)(*item) : refusedReceipt(ledger::PostingResult::Invalid, "an empty item"));
  }
  return receipts;
}
