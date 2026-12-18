#pragma once

#include <string>

#include <initializer_list>

namespace ledger::operations::payments
{

// A planner's input: each part followed by ';'.
std::string getPlannerInput(std::initializer_list<std::string> parts) noexcept;

} // namespace ledger::operations::payments
