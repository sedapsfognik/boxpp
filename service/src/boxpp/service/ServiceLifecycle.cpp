#include <csignal>
#include <iostream>

#include <boxpp/service/CrashHandler.hpp>
#include <boxpp/service/ServiceLifecycle.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

namespace
{

/// The name of a signal that asks for a shutdown, for the log.
const char* shutdownSignalName(const int signum) noexcept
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
    default:
      return "UNKNOWN";
  }
}

} // namespace

ServiceLifecycle* ServiceLifecycle::instance_ = nullptr;

ServiceLifecycle::ServiceLifecycle(const std::string& crashDumpsFolder) noexcept : crashDumpsFolder_(crashDumpsFolder)
{
}

ServiceLifecycle::~ServiceLifecycle() noexcept
{
  cleanup();
}

void ServiceLifecycle::setShutdownCallback(ShutdownCallback callback) noexcept
{
  shutdownCallback_ = std::move(callback);
}

bool ServiceLifecycle::initialize() noexcept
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

void ServiceLifecycle::cleanup() noexcept
{
  if (crashHandlerInitialized_)
  {
    CrashHandler::shutdown();
    crashHandlerInitialized_ = false;
  }
}

bool ServiceLifecycle::isShutdownRequested() const noexcept
{
  return shutdownRequested_.load();
}

void ServiceLifecycle::requestShutdown() noexcept
{
  shutdownRequested_.store(true);
  if (shutdownCallback_)
  {
    shutdownCallback_();
  }
}

ServiceLifecycle* ServiceLifecycle::getInstance() noexcept
{
  return instance_;
}

void ServiceLifecycle::installSignalHandlers() noexcept
{
  // Set this as the active instance for signal handler
  instance_ = this;

  std::signal(SIGTERM, &ServiceLifecycle::signalHandler);
  std::signal(SIGINT, &ServiceLifecycle::signalHandler);
  std::signal(SIGHUP, &ServiceLifecycle::signalHandler);
  std::signal(SIGQUIT, &ServiceLifecycle::signalHandler);
}

void ServiceLifecycle::signalHandler(int signum) noexcept
{
  spdlog::warn("Received signal {} ({})", signum, shutdownSignalName(signum));
  spdlog::warn("Requesting graceful shutdown...");

  if (instance_)
  {
    instance_->requestShutdown();
  }
}

} // namespace boxpp
