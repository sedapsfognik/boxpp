#include <csignal>
#include <iostream>

#include <boxpp/service/CrashHandler.hpp>
#include <boxpp/service/ServiceLifecycle.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

// Static member definition
ServiceLifecycle* ServiceLifecycle::instance_ = nullptr;

ServiceLifecycle::ServiceLifecycle(const std::string& crashDumpsFolder) : crashDumpsFolder_(crashDumpsFolder)
{
}

ServiceLifecycle::~ServiceLifecycle()
{
  cleanup();
}

void ServiceLifecycle::setShutdownCallback(ShutdownCallback callback)
{
  shutdownCallback_ = std::move(callback);
}

bool ServiceLifecycle::initialize()
{
  // Initialize crash handler
  if (!CrashHandler::initialize(crashDumpsFolder_))
  {
    std::cerr << "[WARNING] Failed to initialize crash handler at '" << crashDumpsFolder_ << "', continuing without it" << std::endl;
    crashHandlerInitialized_ = false;
  }
  else
  {
    spdlog::info("Crash handler initialized: {}", crashDumpsFolder_);
    crashHandlerInitialized_ = true;
  }

  // Install signal handlers
  installSignalHandlers();
  spdlog::info("Signal handlers installed (SIGTERM, SIGINT, SIGHUP, SIGQUIT)");

  return true;
}

void ServiceLifecycle::cleanup()
{
  if (crashHandlerInitialized_)
  {
    CrashHandler::shutdown();
    crashHandlerInitialized_ = false;
  }
}

bool ServiceLifecycle::isShutdownRequested() const
{
  return shutdownRequested_.load();
}

void ServiceLifecycle::requestShutdown()
{
  shutdownRequested_.store(true);
  if (shutdownCallback_)
  {
    shutdownCallback_();
  }
}

ServiceLifecycle* ServiceLifecycle::getInstance()
{
  return instance_;
}

void ServiceLifecycle::installSignalHandlers()
{
  // Set this as the active instance for signal handler
  instance_ = this;

  std::signal(SIGTERM, &ServiceLifecycle::signalHandler);
  std::signal(SIGINT, &ServiceLifecycle::signalHandler);
  std::signal(SIGHUP, &ServiceLifecycle::signalHandler);
  std::signal(SIGQUIT, &ServiceLifecycle::signalHandler);
}

void ServiceLifecycle::signalHandler(int signum)
{
  const char* const signame = [signum]() -> const char*
  {
    switch (signum)
    {
      case SIGTERM:
        return "SIGTERM";
      case SIGINT:
        return "SIGINT";
      case SIGHUP:
        return "SIGHUP";
      case SIGQUIT:
        return "SIGQUIT";
    }
    return "UNKNOWN";
  }();

  spdlog::warn("Received signal {} ({})", signum, signame);
  spdlog::warn("Requesting graceful shutdown...");

  if (instance_)
  {
    instance_->requestShutdown();
  }
}

} // namespace boxpp
