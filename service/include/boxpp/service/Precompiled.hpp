#pragma once

// The heavy, stable headers every endpoint file of a service pulls in: the runtime's route macros
// and the libraries behind them (Pistache, nlohmann, Boost.Regex from the validators, protobuf,
// sqlpp11, AMQP, Redis). boxpp_precompile_service_headers(<target>) precompiles this header once
// per endpoints target, so its handlers stop parsing it again one by one. Nothing includes it
// directly; leaving it out (BOXPP_PRECOMPILE_HEADERS=OFF) changes nothing but the build time.

#include <boost/regex.hpp>
#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/ChronRoutes.hpp>
#include <boxpp/service/HttpRoutes.hpp>
#include <boxpp/service/HttpService.hpp>
#include <boxpp/service/Resources.hpp>
#include <boxpp/service/RmqRoutes.hpp>
#include <boxpp/service/TgBotRoutes.hpp>
#include <boxpp/service/WsRoutes.hpp>
#include <google/protobuf/message.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>
#include <sqlpp11/sqlpp11.h>
