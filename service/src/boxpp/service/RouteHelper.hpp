#pragma once

namespace boxpp
{

/// The service as the route helper of one of its handlers.
///
/// A handler macro declares the handler as the member function of a helper struct that derives
/// from the service class and adds nothing else, so the handler body reaches the service's
/// accessors (notesPostgres(), getSettings(), bot() …) as its own. The route then calls the handler
/// on the service object through this cast. The helper must stay empty: never give it a data
/// member (.claude/rules/service-runtime.md).
template<typename RouteHelper, typename Service>
RouteHelper& asRouteHelper(Service& service) noexcept;

} // namespace boxpp

#include <boxpp/service/RouteHelper.tpp>
