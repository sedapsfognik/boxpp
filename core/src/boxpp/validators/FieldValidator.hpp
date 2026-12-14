#pragma once

#include <optional>
#include <string>

#include <boxpp/adapters/DataReader.hpp>

namespace boxpp
{

/// Core interface for all field-level validators.
class FieldValidator
{
public:
  virtual ~FieldValidator() noexcept = default;

  virtual std::optional<std::string> validate(const DataReader& adapter) const noexcept = 0;

  virtual const std::string& getFieldName() const noexcept = 0;
  virtual bool isOptional() const noexcept                 = 0;
  virtual bool isNullable() const noexcept                 = 0;
};

} // namespace boxpp
