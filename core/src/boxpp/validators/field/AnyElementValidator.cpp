#include <boxpp/validators/field/AnyElementValidator.hpp>

namespace boxpp
{

bool AnyElementValidator::validate(const IDataReader& /*reader*/, const std::string& /*fieldName*/, const std::uint64_t /*index*/) noexcept
{
  return true;
}

} // namespace boxpp
