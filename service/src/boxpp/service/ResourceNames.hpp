#pragma once

// The check of the resource names a service declares (DeclaredResources.hpp) against the ones its
// settings configure.

#include <string>
#include <vector>

namespace boxpp
{

/// "a, b, c", or "none": the names in an error message.
std::string joinResourceNames(const std::vector<std::string>& names) noexcept;

/// The problems between what a service declares for one kind and what its
/// settings configure: a duplicate entry, a declared name with no entry, an
/// entry whose name is not declared. Empty when they match.
std::vector<std::string>
checkResourceNames(const std::string& kind, const std::vector<std::string>& declared, const std::vector<std::string>& configured) noexcept;

} // namespace boxpp
