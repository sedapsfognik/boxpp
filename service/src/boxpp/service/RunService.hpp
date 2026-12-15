#pragma once

// A service's main(), out of the box:
//
//   // main.cpp
//   int main(int argc, char** argv)
//   {
//     return boxpp::runService<BillingService>(argc, argv);
//   }

#include <cstdint>

namespace boxpp
{

/// Runs the service `Service` (the class the team writes over its generated base): reads the settings
/// file named on the command line (`<program> <settings.json>`) into the service's settings model
/// (`Service::readSettings`: valid by construction, every resource and no unknown key), initialises
/// libcurl, builds the service from the model and serves until shutdown (BaseService::start()); the
/// service is destroyed before libcurl is cleaned up. EXIT_SUCCESS after a clean shutdown; EXIT_FAILURE, with the reason on
/// stderr, on a wrong command line, an unreadable file, refused settings or a service that couldn't start.
template<typename Service>
std::int32_t runService(std::int32_t argc, char** argv) noexcept;

namespace detail
{

/// Builds the service from its settings and serves until shutdown; the service is gone when it returns.
template<typename Service>
bool serveService(const typename Service::SettingsModel& settings) noexcept;

} // namespace detail

} // namespace boxpp

#include <boxpp/service/RunService.tpp>
