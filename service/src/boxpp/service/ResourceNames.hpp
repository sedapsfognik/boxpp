#pragma once

// The names of a kind's resources in a message (NamedResources' fatal errors).

#include <string>
#include <vector>

namespace boxpp
{

/// "a, b, c", or "none": the names in an error message.
std::string joinResourceNames(const std::vector<std::string>& names) noexcept;

} // namespace boxpp
