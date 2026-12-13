#pragma once

// Every posting endpoint takes a list (`json::array<Model>`) and answers a list of Receipts.

#include "generated/cpp/models/Receipt.hpp"

#include <memory>
#include <vector>

namespace ledger_service
{

// Every item of a batch posted on its own by `post`, in order: one Receipt each (an empty item is
// refused as Invalid). The handler answers the list with its 200 (`Result::ok`); what happened to
// an item is in its Receipt.
template<typename Model>
std::vector<Receipt> each(const std::vector<std::shared_ptr<Model>>& items, Receipt (*post)(const Model& item) noexcept) noexcept;

} // namespace ledger_service

#include "src/glue/Batch.tpp"
