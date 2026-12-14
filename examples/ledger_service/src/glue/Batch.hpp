#pragma once

// Every posting endpoint takes a list (`json::array<Model>`) and answers a list of Receipts.

#include "generated/cpp/models/Receipt.hpp"

#include <memory>
#include <vector>

namespace ledger_service
{

// Posts every item of a batch on its own, in order, through `postItem` (the handler's function for
// one item): one Receipt each, an empty item refused as Invalid. The handler answers the list as 207
// Multi-Status (`Result::multiStatus`): each Receipt is its item's status, posted or refused
// (`Unavailable` too, when the database failed it).
template<typename Model>
std::vector<Receipt> postEach(const std::vector<std::shared_ptr<Model>>& items, Receipt (*postItem)(const Model& item) noexcept) noexcept;

} // namespace ledger_service

#include "src/glue/Batch.tpp"
