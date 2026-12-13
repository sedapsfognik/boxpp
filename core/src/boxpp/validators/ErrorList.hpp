#pragma once

#include <string>

#include <string_view>

namespace boxpp
{

// Accumulates validation error messages using '\n' as a separator.
// Unlike std::ostringstream with '\n' appended after each message,
// this class never produces a trailing '\n'.
class ErrorList
{
public:
  void add(std::string_view message) noexcept;

  [[nodiscard]] bool empty() const noexcept;

  /// The messages, one per line.
  [[nodiscard]] const std::string& str() const& noexcept;
  /// The same, moved out of a list that is about to go.
  [[nodiscard]] std::string str() && noexcept;

private:
  std::string str_;
};

} // namespace boxpp
