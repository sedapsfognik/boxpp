#pragma once

#include <optional>
#include <regex>
#include <string>

#include <boxpp/adapters/data_reader.hpp>
#include <boxpp/validators/field/field_validator_base.hpp>

namespace boxpp
{

// UUID/GUID validator for RFC 4122 standard format only:
// Format: 550e8400-e29b-41d4-a716-446655440000 (8-4-4-4-12 with hyphens)
class UuidFieldValidator : public FieldValidatorBase
{
public:
  explicit UuidFieldValidator(const std::string& fieldName, bool isOptional = false, bool isNullable = false);

  std::optional<std::string> validate(const IDataReader& adapter) const noexcept override;

private:
  static const std::regex& getUuidRegex();
};

} // namespace boxpp
