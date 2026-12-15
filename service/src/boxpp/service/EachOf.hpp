#pragma once

// boxpp::eachOf — a list body answered item by item: one of the service's methods per item, in order,
// each answering its own item, for a 207 Multi-Status (the endpoint's `Result::multiStatus`):
//
//   BOXPP_HTTP(LedgerService, LedgerService& service, CasinoBetPlaced items)
//   {
//     return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::casinoBetPlaced));
//   }
//
// boxpp validated every element of the list before the handler runs (one that isn't a valid model is
// a 400), so an item is never empty; the vector of pointers can't say so, and the service says what an
// empty one would answer: it declares `<Answer> emptyItemAnswer() noexcept` (the ledger's: a Receipt
// refused as Invalid). A service that never calls eachOf doesn't declare it.

#include <memory>
#include <vector>

namespace boxpp
{

/// `answerItem` (a method of `service`) on every item, in order: one answer each, an empty item
/// answered by `service.emptyItemAnswer()`.
template<typename Service, typename Model, typename Answer>
std::vector<Answer>
eachOf(Service& service, const std::vector<std::shared_ptr<Model>>& items, Answer (Service::*answerItem)(const Model& item) noexcept) noexcept;

} // namespace boxpp

#include <boxpp/service/EachOf.tpp>
