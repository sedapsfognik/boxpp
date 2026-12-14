#include <boxpp/adapters/IDataReader.hpp>
#include <boxpp/validators/ObjectValidatorBase.hpp>

namespace boxpp
{

ObjectValidatorBase::ObjectValidatorBase() noexcept = default;

ObjectValidatorBase::~ObjectValidatorBase() noexcept = default;

void ObjectValidatorBase::registerValidator(const IFieldValidator& validator) noexcept
{
  validators_.push_back(&validator);
}

std::optional<std::string> ObjectValidatorBase::validate(const IDataReader& adapter) const noexcept
{
  std::string errors;

  for (const IFieldValidator* validator : validators_)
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
  for (const IFieldValidator* validator : validators_)
  {
    if (validator)
    {
      names.push_back(validator->getFieldName());
    }
  }
  return names;
}

} // namespace boxpp
