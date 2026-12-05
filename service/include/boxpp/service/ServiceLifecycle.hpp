#pragma once

#include <atomic>
#include <functional>
#include <string>

namespace boxpp
{

// Service lifecycle manager that handles signals and crash dumps
// Usage:
//   ServiceLifecycle lifecycle(settings.crash_dumps_folder());
//   lifecycle.setShutdownCallback([&service]() { service.shutdown(); });
//   lifecycle.initialize();
//   // ... run service ...
//   lifecycle.cleanup();

class ServiceLifecycle
{
public:
  using ShutdownCallback = std::function<void()>;

  explicit ServiceLifecycle(const std::string& crashDumpsFolder);

  ~ServiceLifecycle();

  // Set callback to be invoked when shutdown is requested
  void setShutdownCallback(ShutdownCallback callback);

  // Initialize crash handler and signal handlers
  bool initialize();

  // Clean up resources
  void cleanup();

  // Check if shutdown was requested
  bool isShutdownRequested() const;

  // Request shutdown programmatically
  void requestShutdown();

  // Get the singleton instance for signal handler access
  static ServiceLifecycle* getInstance();

private:
  void installSignalHandlers();
  static void signalHandler(int signum);

  std::string crashDumpsFolder_;
  bool crashHandlerInitialized_ = false;
  std::atomic<bool> shutdownRequested_{ false };
  ShutdownCallback shutdownCallback_;

  static ServiceLifecycle* instance_;
};

} // namespace boxpp
