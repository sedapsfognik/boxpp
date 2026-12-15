#pragma once

#include <optional>
#include <string>

namespace boxpp
{

/// An endpoint's credential as the request carries it, read from where the endpoint's `auth:` says
/// (HttpCredentials.hpp): its value, or nothing when the request has none there, and `where`, the
/// place in words, for the 401 ("the x-api-key header").
struct HttpCredential
{
  std::optional<std::string> value;
  std::string where;
};

} // namespace boxpp
