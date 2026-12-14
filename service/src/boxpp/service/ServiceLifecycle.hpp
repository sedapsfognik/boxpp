#pragma once

#include <atomic>
#include <functional>
#include <string>

namespace boxpp
{

/// The process's crash handler and shutdown signals (SIGTERM, SIGINT, SIGHUP, SIGQUIT). A process
/// singleton for signal routing: BaseService owns the one instance; never construct a second.
///
///   ServiceLifecycle lifecycle(settings.crash_dumps_folder());
///   lifecycle.initialize();          // crash handler and signal handlers
///   … run until isShutdownRequested() …
///   lifecycle.cleanup();
class ServiceLifecycle
{
public:
  using ShutdownCallback = std::function<void()>;

  explicit ServiceLifecycle(const std::string& crashDumpsFolder) noexcept;

  ~ServiceLifecycle() noexcept;

  // Set callback to be invoked when shutdown is requested
  void setShutdownCallback(ShutdownCallback callback) noexcept;

  // Initialize crash handler and signal handlers
  bool initialize() noexcept;

  // Clean up resources
  void cleanup() noexcept;

  // Check if shutdown was requested
  bool isShutdownRequested() const noexcept;

  // Request shutdown programmatically
  void requestShutdown() noexcept;

  // Get the singleton instance for signal handler access
  static ServiceLifecycle* getInstance() noexcept;

private:
  void installSignalHandlers() noexcept;
  static void signalHandler(int signum) noexcept;

  std::string crashDumpsFolder_;
  bool crashHandlerInitialized_ = false;
  std::atomic<bool> shutdownRequested_{false};
  ShutdownCallback shutdownCallback_;

  static ServiceLifecycle* instance_;
};

} // namespace boxpp
