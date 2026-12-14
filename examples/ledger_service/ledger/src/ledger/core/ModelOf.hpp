#pragma once

namespace ledger
{

// The model a generated validator builds: AccountData for AccountDataValidator. A validator's
// CreateResult holds the model it built as a std::shared_ptr; this is the type it points to.
template<class Validator>
using ModelOf = typename decltype(Validator::CreateResult::model)::element_type;

} // namespace ledger
