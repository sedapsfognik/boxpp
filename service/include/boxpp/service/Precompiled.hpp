#pragma once

// The stable headers every endpoint file of a service pulls in: the runtime's route macros and what
// they use (Pistache's router, spdlog, the model and validator headers).
// boxpp_precompile_service_headers(<target>) precompiles this header once per endpoints target, so
// its handlers stop parsing it again one by one. Nothing includes it directly; leaving it out
// (BOXPP_PRECOMPILE_HEADERS=OFF) changes nothing but the build time. The resource clients
// (sqlpp11, redis++) are not here: few endpoint files use them, and each includes its own.

#include <boxpp/model/model_validator.hpp>
#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/ChronRoutes.hpp>
#include <boxpp/service/HttpRoutes.hpp>
#include <boxpp/service/RmqRoutes.hpp>
#include <boxpp/service/TgBotRoutes.hpp>
#include <boxpp/service/WsRoutes.hpp>
#include <boxpp/validators/field/string_validator.hpp>
#include <spdlog/spdlog.h>
