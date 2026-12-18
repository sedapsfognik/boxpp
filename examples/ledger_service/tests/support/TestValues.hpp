#pragma once

// Values and models in one expression, for the tests: everything the ledger takes and answers is a
// generated model, so a test builds one the way the code does: a request from its JSON
// (request<V>), any other model from designated initialisers (make<V>({.field = …})), a strong value
// with strong<T>(raw). A value its type refuses is a bug in the test: it stops the test binary at
// once, with the reason.

#include "logic/core/ExpectValid.hpp"
#include "logic/core/Result.hpp"

#include <string>

#include <boxpp/model/ModelValidator.hpp>

namespace ledger::test
{

// A request model from its JSON, exactly as a client sends it: request<BalanceAdjustedValidator>(
// R"({"player_id":1,…})").
template<class Validator>
boxpp::ModelOf<Validator> request(const std::string& json) noexcept;

// Whether the model refuses this JSON (a request without a field it requires).
template<class Validator>
bool refused(const std::string& json) noexcept;

// Any model from its fields: make<MoneyConfigValidator>({.money_type_id = MoneyType::RealMoney, .currency_id = Currency::EUR}).
template<class Validator>
boxpp::ModelOf<Validator> make(const typename boxpp::ModelOf<Validator>::Fields& fields) noexcept;

// A strong value from its raw value: strong<PlayerId>(1), strong<GroupRef>("p0").
template<class T>
T strong(const typename T::value_type& raw) noexcept;

// The value of what a builder that can refuse (operations::transfer of an std::int64_t, getJournalEntrySpec, …) returned.
template<class T>
T must(const Result<T>& result) noexcept;

} // namespace ledger::test

#include "support/TestValues.tpp"
