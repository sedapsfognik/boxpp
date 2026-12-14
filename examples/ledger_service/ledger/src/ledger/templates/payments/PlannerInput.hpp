#pragma once

#include <string>

#include <initializer_list>

namespace ledger::templates::payments
{

// A planner's input: each part followed by ';'.
std::string plannerInput(std::initializer_list<std::string> parts) noexcept;

} // namespace ledger::templates::payments
