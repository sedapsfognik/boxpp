#pragma once

#include <cstdint>

namespace ledger
{

// What arithmetic on money gives: strong numbers compute in their root primitive
// (<boxpp/types/StrongNumberArithmetic.hpp>), and a result is typed again with Cents::create and friends.
// Never a floating-point number.
using Amount = std::int64_t;

} // namespace ledger
