#include "generated/cpp/service/DemoService/DemoService.hpp"

// DemoService lifecycle hooks.
//
// The base service (boxpp::BaseService) creates, wires and runs every
// configured subsystem — HTTP (with auth), WebSocket, RabbitMQ, Redis, MySQL,
// the Telegram bot and the chron scheduler — registering each one's routes and
// starting it only when its settings section is present. Implement only
// service-specific logic here: onInit() runs once LAST, after every configured
// subsystem is up, so it may use any of them; onShutdown() runs once FIRST on
// shutdown, while every subsystem is still alive.

bool DemoService::onInit()
{
  return true;
}

void DemoService::onShutdown()
{
}
