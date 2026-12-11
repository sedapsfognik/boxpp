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
  void add(std::string_view msg) noexcept
  {
    if (!str_.empty())
    {
      str_ += '\n';
    }
    str_.append(msg);
  }

  [[nodiscard]] bool empty() const noexcept
  {
    return str_.empty();
  }

  [[nodiscard]] const std::string& str() const& noexcept
  {
    return str_;
  }

  [[nodiscard]] std::string str() && noexcept
  {
    return std::move(str_);
  }

private:
  std::string str_;
};

} // namespace boxpp
