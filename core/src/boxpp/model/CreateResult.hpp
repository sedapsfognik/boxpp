#pragma once

#include <memory>
#include <optional>
#include <string>

namespace boxpp
{

/// Result of a create() operation.
/// - model: the constructed model instance (nullptr on error)
/// - error: validation error message
template<typename ModelT>
struct CreateResult
{
  bool ok() const noexcept;

  std::shared_ptr<ModelT> model    = nullptr;
  std::optional<std::string> error = std::nullopt;
};

} // namespace boxpp

#include "CreateResult.tpp"
