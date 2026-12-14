#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <random>
#include <string>
#include <thread>

#include <boxpp/service/RequestUuid.hpp>

namespace boxpp
{

namespace
{

/// A seed that differs between threads and between runs: the clock mixed with the thread id.
std::mt19937::result_type seedForThisThread() noexcept
{
  return static_cast<std::mt19937::result_type>(std::chrono::steady_clock::now().time_since_epoch().count() ^
                                                std::hash<std::thread::id>{}(std::this_thread::get_id()));
}

} // namespace

std::string generateRequestUuid() noexcept
{
  static thread_local std::mt19937 generator(seedForThisThread());
  std::uniform_int_distribution<std::uint32_t> distribution;
  const std::uint32_t timeLow            = distribution(generator);
  const std::uint32_t timeMid            = distribution(generator) & 0xFFFFu;
  const std::uint32_t timeHighAndVersion = (distribution(generator) & 0x0FFFu) | 0x4000u; // version 4
  const std::uint32_t clockSequence      = (distribution(generator) & 0x3FFFu) | 0x8000u; // variant 10xx
  const std::uint32_t nodeLow            = distribution(generator);
  const std::uint32_t nodeHigh           = distribution(generator) & 0xFFFFu;
  std::array<char, 37> text{};
  std::snprintf(text.data(), text.size(), "%08x-%04x-%04x-%04x-%04x%08x", timeLow, timeMid, timeHighAndVersion, clockSequence, nodeHigh, nodeLow);
  return std::string(text.data());
}

std::string& threadRequestUuid() noexcept
{
  thread_local std::string requestUuid;
  return requestUuid;
}

} // namespace boxpp
