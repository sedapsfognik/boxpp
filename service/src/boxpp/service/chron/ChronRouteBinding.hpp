#pragma once

#include <vector>

#include <boxpp/service/chron/ChronRoute.hpp>

namespace boxpp
{

class BaseService;

/// Adds every job to the service's chron scheduler; the generated setupChronRoutes() calls it with
/// the routes of its service. The scheduler is started later, after onInit() (BaseService::start()).
void bindChronRoutes(BaseService& service, const std::vector<ChronRoute>& routes) noexcept;

} // namespace boxpp
