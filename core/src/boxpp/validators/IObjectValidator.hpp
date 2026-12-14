#pragma once

#include <optional>
#include <string>

namespace boxpp
{

class IDataReader;

/// Core interface for all object-level validators.
class IObjectValidator
{
public:
  virtual ~IObjectValidator() noexcept;

  virtual std::optional<std::string> validate(const IDataReader& adapter) const noexcept = 0;
};

} // namespace boxpp
