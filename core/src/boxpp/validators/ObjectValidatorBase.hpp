#pragma once

#include <optional>
#include <string>
#include <vector>

#include <boxpp/validators/FieldValidator.hpp>
#include <boxpp/validators/ObjectValidator.hpp>

namespace boxpp
{

class DataReader;

// Base class for all generated object validators.
// Provides a registerValidator() method for field validators and implements
// the validate() method by iterating over all registered validators.
class ObjectValidatorBase : public ObjectValidator
{
public:
  ObjectValidatorBase() noexcept           = default;
  ~ObjectValidatorBase() noexcept override = default;

  // Register a field validator to be checked during validation.
  // @param validator - Reference to the field validator
  void registerValidator(const FieldValidator& validator) noexcept;

  // Validate all registered field validators against the provided data reader.
  // Returns an error message if validation fails, or std::nullopt if
  // successful.
  std::optional<std::string> validate(const DataReader& adapter) const noexcept override;

  // Names of the registered field validators, in registration (declaration)
  // order. Lets a positional reader (e.g. SpaceSeparatedStringReader) bind
  // tokens to the model's fields without hand-listing them at the call site.
  std::vector<std::string> fieldNames() const noexcept;

private:
  std::vector<const FieldValidator*> validators_;
};

} // namespace boxpp
