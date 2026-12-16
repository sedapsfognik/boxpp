#pragma once

#include <cstdlib>
#include <memory>
#include <optional>
#include <string>

#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/detail/ServiceMain.hpp>

namespace boxpp
{

template<typename Service>
std::int32_t runService(const std::int32_t argc, char** const argv) noexcept
{
  const std::optional<std::string> json = detail::settingsJsonOf(argc, argv);
  if (!json)
  {
    return EXIT_FAILURE;
  }

  const CreateResult<typename Service::SettingsModel> settings = Service::readSettings(*json);
  if (!settings.ok() || !settings.model)
  {
    detail::reportRefusedSettings(settings.error.value_or("refused"));
    return EXIT_FAILURE;
  }

  detail::initGlobalLibraries();
  const bool served = detail::serveService<Service>(*settings.model);
  detail::cleanupGlobalLibraries();
  if (!served)
  {
    detail::reportStartFailure();
    return EXIT_FAILURE;
  }

  return EXIT_SUCCESS;
}

namespace detail
{

template<typename Service>
bool serveService(const typename Service::SettingsModel& settings) noexcept
{
  const std::unique_ptr<Service> service = std::make_unique<Service>(settings);
  return service->start();
}

} // namespace detail

} // namespace boxpp
