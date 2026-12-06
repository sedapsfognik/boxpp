#include <chrono>
#include <iomanip>
#include <iostream>
#include <sstream>

#include <boxpp/service/Logger.hpp>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

namespace boxpp
{

Logger::Logger(const std::string& logDirectory, const std::string& logPrefix) : initialized_(false)
{
  try
  {
    // Generate timestamp for log filename
    const auto now  = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    const auto ms   = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;

    std::ostringstream timestamp;
    timestamp << std::put_time(std::localtime(&time), "%Y%m%d_%H%M%S");
    timestamp << "_" << std::setfill('0') << std::setw(3) << ms.count();

    const std::string logPath = logDirectory + "/" + logPrefix + "_" + timestamp.str() + ".log";

    // Create rotating file sink: 10MB max size, 3 rotating files
    const auto file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(logPath, 1024 * 1024 * 10, 3);
    file_sink->set_level(spdlog::level::info);

    // Create console sink
    const auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    console_sink->set_level(spdlog::level::info);

    // Combine both sinks
    const std::vector<spdlog::sink_ptr> sinks{file_sink, console_sink};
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

Logger::~Logger()
{
  if (logger_ && initialized_)
  {
    logger_->info("Logger shutting down");
    logger_->flush();
  }
}

bool Logger::isInitialized() const
{
  return initialized_ && logger_ != nullptr;
}

std::shared_ptr<spdlog::logger> Logger::get() const
{
  return logger_;
}

} // namespace boxpp
