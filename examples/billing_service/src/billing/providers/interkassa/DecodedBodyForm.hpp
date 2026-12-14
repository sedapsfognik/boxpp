#pragma once

#include <map>
#include <string>

#include <string_view>

namespace billing::providers::interkassa
{

/// A form webhook's body the way today's code reads Interkassa's, UnityFinance's (and Kvitum's) webhooks:
/// cpprest's split_query(uri::decode(body)) (DepositAPI.cpp:1251, 1490). The whole body is percent-decoded
/// first ('+' stays '+'), then split on '&' (on ';' where no '&' follows) and each pair on its first '='; a
/// pair without '=' is skipped, a repeated key keeps its last value. The signatures are over exactly these
/// values, so the decoding is kept. TODO(billing): an encoded '&' or '=' in a value breaks the split
/// (Interkassa bug B12, UnityFinance bug 7); kept. Shared with UnityFinance, which speaks the same protocol;
/// TODO(billing): belongs in billing/transport/FormEncoding (docs/requests/unityfinance-interkassa.md).
std::map<std::string, std::string> decodedBodyForm(std::string_view body) noexcept;

} // namespace billing::providers::interkassa
