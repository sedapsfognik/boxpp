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
  static bool initialize(const std::string& dumpPath = "./crashes");

  static void shutdown();

  static std::string getDumpPath();

private:
  static std::string dumpPath_;
  static bool initialized_;

  static void signalHandler(int signum);
  static void writeCrashReport(std::int32_t signum, void* backtrace_symbols[], std::int32_t trace_size);
  static const char* getSignalName(std::int32_t signum);
};

} // namespace boxpp
