#pragma once

#include <cstdint>
#include <string>

namespace boxpp
{

/**
 * Simple crash handler that captures fatal signals and writes crash reports.
 * This is a minimal implementation that doesn't require external dependencies
 * like Breakpad or Crashpad. It handles common crash signals (SIGSEGV, SIGABRT,
 * etc.) and writes stack traces to crash dump files.
 */
class CrashHandler
{
public:
  static bool initialize(const std::string& dumpPath = "./crashes") noexcept;

  static void shutdown() noexcept;

  static std::string getDumpPath() noexcept;

private:
  static std::string dumpPath_;
  static bool initialized_;

  static void signalHandler(int signum) noexcept;
  static void writeCrashReport(std::int32_t signum, void* frames[], std::int32_t traceSize); // safe: backtrace(3)'s C array
  static const char* getSignalName(std::int32_t signum) noexcept;
};

} // namespace boxpp
