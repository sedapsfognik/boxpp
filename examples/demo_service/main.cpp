#include "service/DemoService.hpp"

#include <boxpp/service/RunService.hpp>

// The demo's entrypoint, boxpp's generic main (boxpp::runService, RunService.hpp): `demo_service
// <settings.json>` reads the settings JSON into the service's settings model (DemoServiceSettingsBase,
// generated from the spec's resources: every declared resource, no unknown key), builds DemoService
// (src/service/DemoService.hpp, over the generated DemoServiceBase) from it — the one object that owns
// everything — and serves until shutdown: BaseService::start() connects every resource, calls onInit()
// and only then serves.

int main(int argc, char** argv)
{
  return boxpp::runService<DemoService>(argc, argv);
}
