#include <utility>

#include <boxpp/validators/ErrorList.hpp>

namespace boxpp
{

void ErrorList::add(const std::string_view message) noexcept
{
  if (!str_.empty())
  {
    str_ += '\n';
  }

  str_.append(message);
}

bool ErrorList::empty() const noexcept
{
  return str_.empty();
}

const std::string& ErrorList::str() const& noexcept
{
  return str_;
}

std::string ErrorList::str() && noexcept
{
  return std::move(str_);
}

} // namespace boxpp
