#include <memory>

#include <boxpp/adapters/AdapterRegistry.hpp>
#include <boxpp/adapters/json/NlohmannJsonWriter.hpp>
#include <boxpp/adapters/json/NlohmannJsonWriterRegistration.hpp>
#include <nlohmann/json.hpp>

namespace boxpp
{

namespace
{

// The writer for application/json, unless one is registered already (by the static registrar
// in NlohmannJsonWriter.cpp).
bool registerNlohmannJsonWriterIfAbsent() noexcept
{
  return AdapterRegistry::instance().registerJsonWriterIfAbsent<nlohmann::json>("application/json",
                                                                                [](nlohmann::json& json)
                                                                                {
                                                                                  return std::make_unique<NlohmannJsonWriter>(json);
                                                                                });
}

} // namespace

void ensureNlohmannJsonWriterRegistered() noexcept
{
  // A function-local static: registered by the first call only, thread-safely.
  [[maybe_unused]] static const bool registeredHere = registerNlohmannJsonWriterIfAbsent();
}

} // namespace boxpp
