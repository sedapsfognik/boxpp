#pragma once

#include <optional>
#include <string>

namespace ledger_service
{

// A read: the API's model, or why there is none. A handler answers the model with its 200,
// `missing` (nothing has the id asked for) with its 404 and otherwise `unavailable` (the database is
// down or busy, or holds a row the API can't show) with its 503.
template<typename Model>
struct ReadAnswer
{
  std::optional<Model> model         = std::nullopt;
  std::optional<std::string> missing = std::nullopt;
  std::string unavailable            = {};
};

} // namespace ledger_service
