#include <chrono>
#include <csignal>
#include <cstdint>
#include <fcntl.h>
#include <thread>
#include <unistd.h>

#include <boxpp/client/ServiceProcess.hpp>
#include <curl/curl.h>
#include <sys/wait.h>

namespace boxpp
{

ServiceProcess::ServiceProcess() noexcept = default;

ServiceProcess::~ServiceProcess() noexcept
{
  stop();
}

bool ServiceProcess::start(const std::string& bin, const std::string& config) noexcept
{
  pid_ = fork();
  if (pid_ < 0)
  {
    return false;
  }

  if (pid_ == 0)
  {
    // Child: redirect stdout/stderr to /dev/null, then exec
    const std::int32_t devNull = open("/dev/null", O_WRONLY);
    if (devNull >= 0)
    {
      dup2(devNull, STDOUT_FILENO);
      dup2(devNull, STDERR_FILENO);
      close(devNull);
    }
    execl(bin.c_str(), bin.c_str(), config.c_str(), nullptr);
    _exit(127);
  }
  return true;
}

bool ServiceProcess::waitForReady(const std::string& healthUrl, const std::int32_t timeoutSec) noexcept
{
  CURL* curl = curl_easy_init();
  if (!curl)
  {
    return false;
  }

  curl_easy_setopt(curl, CURLOPT_URL, healthUrl.c_str());
  curl_easy_setopt(
    curl,
    CURLOPT_WRITEFUNCTION,
    +[](char*, std::size_t s, std::size_t n, void*) -> std::size_t
    {
      return s * n;
    });
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, 1L);

  const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSec);

  while (std::chrono::steady_clock::now() < deadline)
  {
    long code         = 0; // curl_easy_getinfo(CURLINFO_RESPONSE_CODE) writes a long
    const CURLcode rc = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    if (rc == CURLE_OK && code == 200)
    {
      curl_easy_cleanup(curl);
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
  }
  curl_easy_cleanup(curl);
  return false;
}

void ServiceProcess::stop() noexcept
{
  if (pid_ > 0)
  {
    kill(pid_, SIGTERM);
    std::int32_t status = 0;
    waitpid(pid_, &status, WNOHANG);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    if (waitpid(pid_, &status, WNOHANG) == 0)
    {
      kill(pid_, SIGKILL);
    }
    pid_ = -1;
  }
}

} // namespace boxpp
