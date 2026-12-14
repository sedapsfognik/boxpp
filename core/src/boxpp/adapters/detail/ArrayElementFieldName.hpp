#pragma once

#include <string>

namespace boxpp::detail
{

/// The field a scalar array element is read by. A reader hands out a scalar element of an array as
/// a model with this one field ("value"), so the scalar field validators, which validate a named
/// field, check array elements too (ElementValidatorInvoker). Every JSON reader wraps its scalar
/// elements under this name.
const std::string& arrayElementFieldName() noexcept;

} // namespace boxpp::detail
