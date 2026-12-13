#pragma once

namespace boxpp::detail
{

/// One address per JSON type: what a type-erased JSON writer in AdapterRegistry checks its
/// output against (it works with a type only forward-declared, unlike typeid).
template<typename JsonType>
inline constexpr char kJsonTypeTag = 0;

} // namespace boxpp::detail
