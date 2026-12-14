#pragma once

#include <optional>
#include <string>

#include <boxpp/adapters/IDataReader.hpp>

namespace boxpp
{

/// Core interface for all field-level validators.
class IFieldValidator
{
public:
  virtual ~IFieldValidator() noexcept;

  virtual std::optional<std::string> validate(const IDataReader& adapter) const noexcept = 0;

  virtual const std::string& getFieldName() const noexcept = 0;
  virtual bool isOptional() const noexcept                 = 0;
  virtual bool isNullable() const noexcept                 = 0;
};

} // namespace boxpp
