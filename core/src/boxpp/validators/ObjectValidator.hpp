#pragma once

#include <optional>
#include <string>

namespace boxpp
{

class DataReader;

/// Core interface for all object-level validators.
class ObjectValidator
{
public:
  virtual ~ObjectValidator() noexcept = default;

  virtual std::optional<std::string> validate(const DataReader& adapter) const noexcept = 0;
};

} // namespace boxpp
