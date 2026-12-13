#pragma once

namespace boxpp
{

/// Registers the nlohmann JSON writer for application/json, once, unless the static
/// registrar in NlohmannJsonWriter.cpp already did. That registrar is dropped when a program
/// links boxpp::core statically without referencing the file (a generated client used
/// without the service), so code that writes JSON through the registry calls this first.
void ensureNlohmannJsonWriterRegistered() noexcept;

} // namespace boxpp
