#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace demo::storage
{

/// A counter's new value, or why Redis couldn't give it.
struct Counted
{
  std::int64_t value               = 0;
  std::optional<std::string> error = std::nullopt;
};

} // namespace demo::storage
