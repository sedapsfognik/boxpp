#pragma once

// What a template reads out of the validated request model it takes (protocol/spec/models/requests,
// rmq): a request's money as the engine's Unit and Funds, its optional ids and texts as strings. A
// template takes the request itself, `adjusted(meta, request)`, so a handler only passes its body
// on, and every one of these conversions happens here, once.

#include "ledger/core/errors.h"
#include "ledger/core/types.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ledger::templates
{

// The engine's unit of a MoneyConfig or of any Funds: its money type and currency, always both.
template<class M>
Unit unitOf(const M& m) noexcept
{
  return Unit{
    .moneyType = m.money_type_id(),
    .currency  = m.currency_id(),
  };
}

// The amount of any Funds (Funds, FundsOrZero, FundsChange, SignedFunds), in minor units.
template<class F>
Amount centsOf(const F& f) noexcept
{
  return f.amount().value();
}

// Any request Funds as the engine's.
template<class F>
Funds fundsOf(const F& f) noexcept
{
  return Funds{
    .unit   = unitOf(f),
    .amount = centsOf(f),
  };
}

// A nested Funds or MoneyConfig is a shared model: absent (an optional field) is nullopt.
template<class F>
std::optional<Funds> fundsOf(const std::shared_ptr<const F>& f) noexcept
{
  return f ? std::optional<Funds>(fundsOf(*f)) : std::nullopt;
}

template<class M>
std::optional<Unit> unitOf(const std::shared_ptr<const M>& m) noexcept
{
  return m ? std::optional<Unit>(unitOf(*m)) : std::nullopt;
}

// An optional id or text of a request (RefId, uuid, Actor, Comment) as the engine's string.
template<class T>
std::optional<std::string> textOf(const std::optional<T>& v) noexcept
{
  return v ? std::optional<std::string>(v->value()) : std::nullopt;
}

// A list of ids or texts (RefId, …) as the engine's strings.
template<class T>
std::vector<std::string> textsOf(const std::vector<T>& values) noexcept
{
  std::vector<std::string> out;
  out.reserve(values.size());
  for (const auto& v : values)
  {
    out.push_back(v.value());
  }
  return out;
}

// A required nested model a template can't do without. A validated request always has it, so a
// null one is refused (Invalid), never dereferenced.
template<class T>
Result<T> required(const std::optional<T>& value, const char* field) noexcept
{
  return value ? Result<T>::of(*value) : Result<T>::fail(std::string(field) + " is missing");
}

} // namespace ledger::templates
