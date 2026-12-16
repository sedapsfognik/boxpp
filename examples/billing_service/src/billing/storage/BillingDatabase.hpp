#pragma once

#include <string_view>

namespace billing
{

// Billing's database as its storage failures name it ("postgres 'billing' is not connected").
inline constexpr std::string_view billingDatabase = "postgres 'billing'";

} // namespace billing
