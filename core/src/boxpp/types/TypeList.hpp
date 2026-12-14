#pragma once

namespace boxpp
{

/// A strong number's line: itself, then its strong ancestors (`using lineage = TypeList<…>`).
template<typename... T>
struct TypeList
{
};

} // namespace boxpp
