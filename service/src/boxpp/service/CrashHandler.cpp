#include <array>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <unistd.h>

#include <boxpp/service/CrashHandler.hpp>
#include <sys/types.h>

#ifdef __APPLE__
#include <execinfo.h>
#elif __linux__
#include <execinfo.h>
#endif

namespace boxpp
{

// Static member definitions
std::string CrashHandler::dumpPath_;
bool CrashHandler::initialized_ = false;

std::string CrashHandler::getDumpPath() noexcept
{
  return dumpPath_;
}

const char* CrashHandler::getSignalName(const std::int32_t signum) noexcept
{
  switch (signum)
  {
    case SIGSEGV:
      return "SIGSEGV (Segmentation Fault)";
    case SIGABRT:
      return "SIGABRT (Abort)";
    case SIGFPE:
      return "SIGFPE (Floating Point Exception)";
    case SIGILL:
      return "SIGILL (Illegal Instruction)";
    case SIGBUS:
      return "SIGBUS (Bus Error)";
    default:
      return "UNKNOWN";
  }
}

void CrashHandler::signalHandler(int signum) noexcept
{
  // Capture stack trace
  constexpr std::int32_t maxFrames = 128;
  void* traceBuffer[maxFrames]; // safe: backtrace(3) fills a C array

#if defined(__APPLE__) || defined(__linux__)
  const std::int32_t traceSize = backtrace(traceBuffer, maxFrames);
  char** const symbols         = backtrace_symbols(traceBuffer, traceSize);

  writeCrashReport(signum, reinterpret_cast<void**>(symbols), traceSize); // safe: backtrace_symbols(3) returns char*[]

  free(symbols);
#else
  writeCrashReport(signum, nullptr, 0);
#endif

  // Re-raise the signal to get default behavior (core dump if enabled)
  std::signal(signum, SIG_DFL);
  std::raise(signum);
}

void CrashHandler::writeCrashReport(const std::int32_t signum, void* frames[], const std::int32_t traceSize) // safe: backtrace(3)'s C array
{
  // Get current timestamp
  const std::time_t now = std::time(nullptr);
  std::array<char, 64> timestampBuffer{};
  std::tm local{};
  localtime_r(&now, &local);
  std::strftime(timestampBuffer.data(), timestampBuffer.size(), "%Y-%m-%d_%H-%M-%S", &local);
  const std::string timestamp(timestampBuffer.data());

  // Create crash dump filename
  const std::string dumpFilename = dumpPath_ + "/crash_" + timestamp + "_pid" + std::to_string(getpid()) + ".txt";

  // Write to stderr immediately
  std::cerr << "\n========================================" << std::endl;
  std::cerr << "[CRASH] Application crashed!" << std::endl;
  std::cerr << "[CRASH] Signal: " << signum << " - " << getSignalName(signum) << std::endl;
  std::cerr << "[CRASH] Time: " << timestamp << std::endl;
  std::cerr << "[CRASH] PID: " << getpid() << std::endl;
  std::cerr << "[CRASH] Writing crash report to: " << dumpFilename << std::endl;
  std::cerr << "========================================\n" << std::endl;

  // Try to write crash dump file
  std::ofstream dumpFile(dumpFilename);
  if (dumpFile.is_open())
  {
    dumpFile << "========================================\n";
    dumpFile << "CRASH REPORT\n";
    dumpFile << "========================================\n\n";
    dumpFile << "Time: " << timestamp << "\n";
    dumpFile << "Signal: " << signum << " - " << getSignalName(signum) << "\n";
    dumpFile << "PID: " << getpid() << "\n\n";

    if (frames && traceSize > 0)
    {
      dumpFile << "Stack Trace:\n";
      dumpFile << "----------------------------------------\n";
      for (std::int32_t i = 0; i < traceSize; ++i)
      {
        dumpFile << "#" << i << " " << static_cast<char*>(frames[i]) << "\n";       // safe: i < traceSize, backtrace(3)'s count
        std::cerr << "#" << i << " " << static_cast<char*>(frames[i]) << std::endl; // safe: i < traceSize, backtrace(3)'s count
      }
      dumpFile << "----------------------------------------\n\n";
    }
    else
    {
      dumpFile << "Stack trace not available on this platform\n\n";
    }

    dumpFile << "========================================\n";
    dumpFile.close();

    std::cerr << "[CRASH] Crash report written successfully" << std::endl;
  }
  else
  {
    std::cerr << "[CRASH] ERROR: Could not write crash report to " << dumpFilename << std::endl;
  }
}

bool CrashHandler::initialize(const std::string& dumpPath) noexcept
{
  if (initialized_)
  {
    std::cerr << "[CrashHandler] Already initialized" << std::endl;
    return true;
  }

  dumpPath_ = dumpPath;

  // Create crash dump directory
  const std::string mkdirCmd = "mkdir -p \"" + dumpPath + "\"";
  const std::int32_t result  = std::system(mkdirCmd.c_str());
  if (result != 0)
  {
    std::cerr << "[CrashHandler] Failed to create crash dump directory: " << dumpPath << std::endl;
    return false;
  }

  std::cout << "[CrashHandler] Initializing crash handler" << std::endl;
  std::cout << "[CrashHandler] Crash dumps will be written to: " << dumpPath << std::endl;

  // Install signal handlers for common crash signals
  std::signal(SIGSEGV, signalHandler); // Segmentation fault
  std::signal(SIGABRT, signalHandler); // Abort
  std::signal(SIGFPE, signalHandler);  // Floating point exception
  std::signal(SIGILL, signalHandler);  // Illegal instruction
  std::signal(SIGBUS, signalHandler);  // Bus error

  initialized_ = true;
  std::cout << "[CrashHandler] Crash handler initialized successfully" << std::endl;
  std::cout << "[CrashHandler] Monitoring signals: SIGSEGV, SIGABRT, SIGFPE, "
               "SIGILL, SIGBUS"
            << std::endl;

  return true;
}

void CrashHandler::shutdown() noexcept
{
  if (!initialized_)
  {
    return;
  }

  std::cout << "[CrashHandler] Shutting down crash handler" << std::endl;

  // Restore default signal handlers
  std::signal(SIGSEGV, SIG_DFL);
  std::signal(SIGABRT, SIG_DFL);
  std::signal(SIGFPE, SIG_DFL);
  std::signal(SIGILL, SIG_DFL);
  std::signal(SIGBUS, SIG_DFL);

  initialized_ = false;
}

} // namespace boxpp
