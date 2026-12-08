#pragma once

#include <optional>
#include <string>

namespace boxpp
{

class IDataReader;

// Core interface for all object-level validators.
// This was previously declared in validators/object/i_object_validator.hpp.

class IObjectValidator
{
public:
  virtual ~IObjectValidator() noexcept = default;

  virtual std::optional<std::string> validate(const IDataReader& adapter) const noexcept = 0;
};

} // namespace boxpp
