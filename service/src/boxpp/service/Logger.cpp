#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>

#include <boxpp/service/Logger.hpp>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

namespace boxpp
{

Logger::Logger(const std::string& logDirectory, const std::string& logPrefix) noexcept : initialized_(false)
{
  try // nothrow: spdlog (a log file it can't open throws spdlog_ex)
  {
    // Generate timestamp for log filename
    const std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
    const std::time_t time                          = std::chrono::system_clock::to_time_t(now);
    const std::chrono::milliseconds milliseconds    = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;

    std::ostringstream timestamp;
    std::tm local{};
    localtime_r(&time, &local);
    timestamp << std::put_time(&local, "%Y%m%d_%H%M%S");
    timestamp << "_" << std::setfill('0') << std::setw(3) << milliseconds.count();

    const std::string logPath = logDirectory + "/" + logPrefix + "_" + timestamp.str() + ".log";

    // Create rotating file sink: 10MB max size, 3 rotating files
    const auto fileSink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(logPath, 1024 * 1024 * 10, 3);
    fileSink->set_level(spdlog::level::info);

    // Create console sink
    const auto consoleSink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    consoleSink->set_level(spdlog::level::info);

    // Combine both sinks
    const std::vector<spdlog::sink_ptr> sinks{fileSink, consoleSink};
    logger_ = std::make_shared<spdlog::logger>(logPrefix, sinks.begin(), sinks.end());
    logger_->set_level(spdlog::level::info);
    logger_->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");

    // Register as default logger for global spdlog:: calls
    spdlog::set_default_logger(logger_);
    spdlog::flush_every(std::chrono::seconds(1));

    initialized_ = true;
    logger_->info("Logger initialized: {}", logPath);
  }
  catch (const std::exception& e)
  {
    std::cerr << "[ERROR] Failed to initialize logger: " << e.what() << std::endl;
    initialized_ = false;
  }
}

Logger::Logger(Logger&&) noexcept = default;

Logger& Logger::operator=(Logger&&) noexcept = default;

Logger::~Logger() noexcept
{
  if (logger_ && initialized_)
  {
    logger_->info("Logger shutting down");
    logger_->flush();
  }
}

bool Logger::isInitialized() const noexcept
{
  return initialized_ && logger_ != nullptr;
}

std::shared_ptr<spdlog::logger> Logger::get() const noexcept
{
  return logger_;
}

} // namespace boxpp
