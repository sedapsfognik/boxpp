#pragma once

#include <cstdint>
#include <string>

#include <sys/types.h>

namespace boxpp
{

/// RAII subprocess manager.
///
/// Forks a child process that runs the given binary with one argument, and
/// kills it (SIGTERM then SIGKILL) when the object goes out of scope.
/// Primarily useful for integration tests that need to bring up a service
/// binary before running requests against it.
///
/// Requires: libcurl for waitForReady(), POSIX for fork/exec/kill.
class ServiceProcess
{
public:
  ServiceProcess() noexcept = default;
  ~ServiceProcess() noexcept;

  ServiceProcess(const ServiceProcess&)            = delete;
  ServiceProcess& operator=(const ServiceProcess&) = delete;

  /// Fork and exec `bin` with `config` as argv[1].
  /// Redirects the child's stdout/stderr to /dev/null.
  /// @returns true if fork succeeded.
  bool start(const std::string& bin, const std::string& config) noexcept;

  /// Poll `healthUrl` (HTTP GET) until a 200 response or the timeout expires.
  /// Uses a 1-second per-attempt curl timeout with 400 ms sleep between tries.
  /// @param timeoutSec  Maximum total seconds to wait.
  /// @returns true if the service became healthy within the timeout.
  bool waitForReady(const std::string& healthUrl, std::int32_t timeoutSec) noexcept;

  /// Send SIGTERM; if the process does not exit within 300 ms, send SIGKILL.
  void stop() noexcept;

private:
  pid_t pid_{-1};
};

} // namespace boxpp
