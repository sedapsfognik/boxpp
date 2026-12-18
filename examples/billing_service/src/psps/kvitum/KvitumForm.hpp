#pragma once

#include <map>
#include <string>

#include <string_view>

namespace billing::psps::kvitum
{

/// Kvitum's callback body (application/x-www-form-urlencoded) the way today's handler reads it:
/// cpprest's split_query(uri::decode(body)) (DepositAPI.cpp:1121). The whole body is percent-decoded
/// first ('+' stays '+'), then split on '&' (on ';' where no '&' follows) and each pair on its first '=';
/// a pair without '=' is skipped, a repeated key keeps its last value. The callback's signature is over
/// these values (KvitumSignature), so the decoding is kept.
/// TODO(billing): an encoded '&', '=' or '%' in a value is split or decoded wrongly (bug 6: decode, then
/// split, then decode again when signing); kept. Today: DepositAPI.cpp:1121, KvitumPp.cpp:457-460.
/// TODO(billing): the same reader as Interkassa's getDecodedBodyForm; one copy belongs in
/// psps/transport/FormEncoding (docs/requests/kvitum-p2pay.md).
std::map<std::string, std::string> getCallbackFields(std::string_view body) noexcept;

} // namespace billing::psps::kvitum
