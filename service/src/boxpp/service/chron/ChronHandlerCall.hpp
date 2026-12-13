#pragma once

#include <functional>

#include <boxpp/service/chron/ChronResult.hpp>
#include <boxpp/service/chron/ChronRoute.hpp>

namespace boxpp
{

/// Runs a BOXPP_CHRON handler inside guardHandler: an exception becomes the job's error result
/// ("uncaught exception: …"), which the scheduler logs.
ChronResult runChronHandler(const ChronRoute& route, const std::function<ChronResult()>& handler) noexcept;

} // namespace boxpp
