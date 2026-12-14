#pragma once

#include <string>

#include <string_view>

namespace billing::providers::monofop
{

/// Our payment transaction's uuid in a Monobank webhook's `destination` ("<description> <uuid>", as CastaPay
/// writes it): the text after the last space, or the whole text when it has none (MonoFopPp.cpp:66-67).
/// TODO(billing): free text set by a third party (bug #8); the direct flow would carry it in `reference`. Kept.
std::string transactionUuidText(std::string_view destination) noexcept;

} // namespace billing::providers::monofop
