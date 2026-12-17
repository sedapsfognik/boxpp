// CurlTransport against a small HTTP/1.1 server on 127.0.0.1 that answers every request 200 and
// counts the connections it accepted: calls share connections instead of opening one each.

#include <array>
#include <atomic>
#include <charconv>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

#include <arpa/inet.h>
#include <boxpp/CheckedAccess.hpp>
#include <boxpp/client/CurlTransport.hpp>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>

namespace
{

// Answers every request on every connection with 200 and `{}`, keeping the connection open, until
// destroyed. Counts the connections it accepted.
class KeepAliveServer
{
public:
  KeepAliveServer() noexcept;
  KeepAliveServer(const KeepAliveServer&)            = delete;
  KeepAliveServer& operator=(const KeepAliveServer&) = delete;
  ~KeepAliveServer() noexcept;

  std::string url() const noexcept;
  std::uint32_t connections() const noexcept;

private:
  void acceptConnections() noexcept;
  static void answerRequests(std::int32_t connection) noexcept;

  std::int32_t listener_ = -1;
  std::uint16_t port_    = 0;
  std::atomic<std::uint32_t> connections_{0};
  std::mutex mutex_;
  std::vector<std::int32_t> open_;
  std::vector<std::thread> servers_;
  std::thread acceptor_;
};

KeepAliveServer::KeepAliveServer() noexcept : listener_(socket(AF_INET, SOCK_STREAM, 0))
{
  sockaddr_in address{};
  address.sin_family      = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port        = 0; // any free port
  socklen_t length        = sizeof(address);
  sockaddr* const generic = reinterpret_cast<sockaddr*>(&address); // safe: the socket API takes the address as a sockaddr*

  const bool listening =
    listener_ >= 0 && bind(listener_, generic, sizeof(address)) == 0 && listen(listener_, 64) == 0 && getsockname(listener_, generic, &length) == 0;

  port_ = listening ? ntohs(address.sin_port) : 0;
  if (listening)
  {
    acceptor_ = std::thread(
      [this]() noexcept
      {
        acceptConnections();
      });
  }
}

KeepAliveServer::~KeepAliveServer() noexcept
{
  shutdown(listener_, SHUT_RDWR); // wakes accept()
  close(listener_);
  if (acceptor_.joinable())
  {
    acceptor_.join();
  }

  {
    const std::lock_guard<std::mutex> lock(mutex_);
    for (const std::int32_t connection : open_)
    {
      shutdown(connection, SHUT_RDWR); // wakes recv()
    }
  }

  for (std::thread& server : servers_)
  {
    server.join();
  }
}

std::string KeepAliveServer::url() const noexcept
{
  return "http://127.0.0.1:" + std::to_string(port_) + "/echo";
}

std::uint32_t KeepAliveServer::connections() const noexcept
{
  return connections_.load();
}

void KeepAliveServer::acceptConnections() noexcept
{
  for (;;)
  {
    const std::int32_t connection = accept(listener_, nullptr, nullptr);
    if (connection < 0)
    {
      return; // the listener was shut down
    }

    ++connections_;
    const std::lock_guard<std::mutex> lock(mutex_);
    open_.push_back(connection);
    servers_.emplace_back(
      [connection]() noexcept
      {
        answerRequests(connection);
      });
  }
}

void KeepAliveServer::answerRequests(const std::int32_t connection) noexcept
{
  const std::string answer = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}";
  std::string received;
  std::array<char, 4096> chunk{};
  for (;;)
  {
    const std::uint64_t headersEnd = received.find("\r\n\r\n");
    if (headersEnd != std::string::npos)
    {
      // A whole request: its headers and the body its Content-Length announces.
      const std::uint64_t lengthAt = received.find("Content-Length: ");
      std::uint64_t bodyLength     = 0;
      if (lengthAt != std::string::npos && lengthAt < headersEnd)
      {
        const std::string_view digits = boxpp::slice(received, lengthAt + 16, headersEnd - lengthAt - 16);
        std::from_chars(digits.data(), digits.data() + digits.size(), bodyLength);
      }

      if (received.size() >= headersEnd + 4 + bodyLength)
      {
        received.erase(0, headersEnd + 4 + bodyLength);
        if (send(connection, answer.data(), answer.size(), 0) < 0)
        {
          break;
        }

        continue;
      }
    }

    const ssize_t got = recv(connection, chunk.data(), chunk.size(), 0);
    if (got <= 0)
    {
      break; // the client closed the connection, or the server is stopping
    }

    received.append(chunk.data(), static_cast<std::uint64_t>(got));
  }

  close(connection);
}

class CurlTransportTest : public ::testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    curl_global_init(CURL_GLOBAL_ALL);
  }
};

std::int32_t postOnce(boxpp::CurlTransport& transport, const std::string& url) noexcept
{
  return transport.post(url, R"({"n":1})", "application/json", {}).statusCode;
}

} // namespace

TEST_F(CurlTransportTest, CallsInARowShareOneConnection)
{
  KeepAliveServer server;
  ASSERT_NE(server.url(), "http://127.0.0.1:0/echo") << "the test server didn't start";
  boxpp::CurlTransport transport;
  for (std::uint32_t call = 0; call < 5; ++call)
  {
    EXPECT_EQ(postOnce(transport, server.url()), 200);
  }

  EXPECT_EQ(server.connections(), 1u) << "every call opened its own connection";
}

TEST_F(CurlTransportTest, ConcurrentCallsAllSucceedAndReuseConnections)
{
  KeepAliveServer server;
  ASSERT_NE(server.url(), "http://127.0.0.1:0/echo") << "the test server didn't start";
  boxpp::CurlTransport transport;
  std::atomic<std::uint32_t> answered{0};
  std::vector<std::thread> threads;
  for (std::uint32_t thread = 0; thread < 8; ++thread)
  {
    threads.emplace_back(
      [&transport, &server, &answered]() noexcept
      {
        for (std::uint32_t call = 0; call < 25; ++call)
        {
          answered += postOnce(transport, server.url()) == 200 ? 1 : 0;
        }
      });
  }

  for (std::thread& thread : threads)
  {
    thread.join();
  }

  EXPECT_EQ(answered.load(), 200u);
  EXPECT_LE(server.connections(), 8u) << "at most one connection per call running at once";
}

TEST_F(CurlTransportTest, AFailedCallLeavesTheTransportUsable)
{
  boxpp::CurlTransport transport;
  EXPECT_EQ(postOnce(transport, "http://127.0.0.1:1/nothing-listens"), 0);
  KeepAliveServer server;
  ASSERT_NE(server.url(), "http://127.0.0.1:0/echo") << "the test server didn't start";
  EXPECT_EQ(postOnce(transport, server.url()), 200);
  EXPECT_EQ(postOnce(transport, server.url()), 200);
  EXPECT_EQ(server.connections(), 1u);
}
