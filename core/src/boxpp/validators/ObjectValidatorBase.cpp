#include <boxpp/adapters/DataReader.hpp>
#include <boxpp/validators/ObjectValidatorBase.hpp>

namespace boxpp
{

void ObjectValidatorBase::registerValidator(const FieldValidator& validator) noexcept
{
  validators_.push_back(&validator);
}

std::optional<std::string> ObjectValidatorBase::validate(const DataReader& adapter) const noexcept
{
  std::string errors;

  for (const FieldValidator* validator : validators_)
  {
    if (!validator)
    {
      continue;
    }

    const std::string& fieldName = validator->getFieldName();

    if (const std::optional<std::string> error = validator->validate(adapter))
    {
      if (!errors.empty())
      {
        errors += "; ";
      }

      errors += "[" + fieldName + "] ";
      errors += *error;
    }
  }

  if (errors.empty())
  {
    return std::nullopt;
  }

  return errors;
}

std::vector<std::string> ObjectValidatorBase::fieldNames() const noexcept
{
  std::vector<std::string> names;
  names.reserve(validators_.size());
  for (const FieldValidator* validator : validators_)
  {
    if (validator)
    {
      names.push_back(validator->getFieldName());
    }
  }

  return names;
}

} // namespace boxpp
