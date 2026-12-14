#pragma once

#include <memory>
#include <optional>

namespace boxpp::detail
{

template<typename ElementValidator>
bool ElementValidatorInvoker<ElementValidator>::validate(const IDataReader& reader, const std::string& fieldName, const std::uint64_t index) noexcept
{
  const std::unique_ptr<IDataReader> elementReader = reader.getArrayFieldElement(fieldName, index);
  if (!elementReader)
  {
    return false;
  }
  const ElementValidator validator{};
  const std::optional<std::string> error = validator.validate(*elementReader);
  return !error.has_value();
}

} // namespace boxpp::detail
