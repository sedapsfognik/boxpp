#pragma once

#include "Account.hpp"
#include "MoneyConfig.hpp"

#include <string>

namespace ledger
{

// A model as compact JSON, written by its generated validator: the text the ledger's words (errors,
// planner inputs) show a money config or an account in. The same model always gives the same text
// (keys in name order, numbers in decimal), so it is stable as long as the model's spec is.
// `{"currency_id":978,"money_type_id":1}`; `{"currency_id":978,"money_type_id":1,"owner_id":5,"ref":"t1","type_id":1}`.
std::string jsonText(const MoneyConfig& moneyConfig) noexcept;
std::string jsonText(const Account& account) noexcept;

} // namespace ledger
