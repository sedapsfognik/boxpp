#pragma once

#include <amqpcpp.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <amqpcpp/libevent.h>
#include <event2/event.h>
#include <settings/RmqSettings.hpp>

namespace boxpp
{

/**
 * @brief RabbitMQ client wrapper using AMQP-CPP
 *
 * One per `resources.rabbitmq` name. Lifecycle, like WsServer and TgBotClient:
 * connect(), declare/consume (BaseService registers the routes), start() — the
 * client runs its event loop on its own thread from then on, delivering
 * messages to the consumers and sending publishes and acks — and stop() /
 * disconnect() / the destructor, which stop the loop and join the thread.
 *
 * AMQP-CPP's connection and channel are not thread-safe: once the loop runs, every
 * call into them happens on the loop thread. The consumers' callbacks (and the
 * acks, nacks and response publishes they make) already run there; publish() from
 * any other thread (a request's outbox delivery) is handed to the loop thread and
 * waits for it, so publishes from many threads never interleave their frames.
 *
 * The channel is in confirm mode: a publish off the loop thread answers true only once the broker
 * confirmed it (at most the settings' publish_timeout), so what the outbox marks delivered is the
 * broker's. A nack, a lost channel or no confirm in time answers false and the outbox sends it again
 * (a consumer may get a message twice: at least once). A publish on the loop thread (a consumer's
 * response) can't wait for its own confirm, which only the loop reads: it answers whether it was sent.
 *
 * The client remembers what it declared (exchanges, queues, bindings, consumers). When the broker
 * closes the channel or the connection, or refuses it at start (still starting), the loop thread
 * opens a new connection after a backoff (the settings' reconnect_first_backoff, doubling to
 * reconnect_max_backoff) and declares all of it again, consumers included; publish() answers false
 * meanwhile, so the outbox keeps what it couldn't send. The loop's timings are the connection's
 * settings (RmqSettings).
 */
class RmqClient
{
public:
  using MessageCallback = std::function<void(const std::string& message, const std::string& routingKey, uint64_t deliveryTag)>;
  using ErrorCallback   = std::function<void(const std::string& error)>;

  /// `name` is the connection's in the spec's `resources.rabbitmq` (its logs say it).
  RmqClient(std::string name, RmqSettings::CPtr settings) noexcept;
  ~RmqClient() noexcept;

  RmqClient(const RmqClient&)            = delete;
  RmqClient& operator=(const RmqClient&) = delete;

  /**
   * @brief Connect to RabbitMQ server
   * @return true if connection successful, false otherwise
   */
  bool connect() noexcept;

  /**
   * @brief Disconnect from RabbitMQ server
   */
  void disconnect() noexcept;

  /**
   * @brief Check if connected to RabbitMQ
   */
  bool isConnected() const noexcept;

  /**
   * @brief Declare an exchange
   * @param name Exchange name
   * @param type Exchange type (direct, fanout, topic, headers)
   * @param durable Whether the exchange survives broker restart
   * @param autoDelete Whether the exchange is deleted when no longer used
   * @return true if successful
   */
  bool declareExchange(const std::string& name, const std::string& type = "topic", bool durable = true, bool autoDelete = false) noexcept;

  /**
   * @brief Declare a queue
   * @param name Queue name (empty for server-generated name)
   * @param durable Whether the queue survives broker restart
   * @param exclusive Whether the queue is used by only one connection
   * @param autoDelete Whether the queue is deleted when no longer used
   * @return The requested queue name. The declaration is asynchronous: a
   *         server-generated name (empty `name`) is only logged once the
   *         broker replies.
   */
  std::string declareQueue(const std::string& name = "", bool durable = true, bool exclusive = false, bool autoDelete = false) noexcept;

  /**
   * @brief Bind a queue to an exchange
   * @param queue Queue name
   * @param exchange Exchange name
   * @param routingKey Routing key pattern
   * @return true if successful
   */
  bool bindQueue(const std::string& queue, const std::string& exchange, const std::string& routingKey) noexcept;

  /**
   * @brief Publish a message to an exchange
   *
   * From any thread. Off the loop thread, the publish is handed to it and this waits until
   * the broker confirmed it (at most the settings' publish_timeout).
   * @param exchange Exchange name
   * @param routingKey Routing key
   * @param message Message content
   * @param persistent Whether the message survives broker restart
   * @return true when the broker confirmed the message (on the loop thread or before
   *         start(): when it was sent); false when not connected, while the channel is
   *         down (the loop thread reconnects), when the broker refused it, or when no
   *         confirm came in time: the caller keeps the message, the outbox retries it
   */
  bool publish(const std::string& exchange, const std::string& routingKey, const std::string& message, bool persistent = true) noexcept;

  /**
   * @brief Start consuming messages from a queue
   * @param queue Queue name
   * @param onMessage Callback for received messages
   * @param onError Callback for errors
   * @param autoAck Whether to automatically acknowledge messages
   * @return The queue's name (the broker's consumer tag is only logged, when it
   *         replies); empty on failure
   */
  std::string consume(const std::string& queue, MessageCallback onMessage, ErrorCallback onError = nullptr, bool autoAck = false) noexcept;

  /**
   * @brief Stop consuming messages
   * @param consumerTag Consumer tag returned by consume()
   * @return true if successful
   */
  bool cancelConsume(const std::string& consumerTag) noexcept;

  /**
   * @brief Acknowledge a message
   * @param deliveryTag Message delivery tag
   * @param multiple Acknowledge all messages up to and including this one
   * @return true if successful
   */
  bool ack(uint64_t deliveryTag, bool multiple = false) noexcept;

  /**
   * @brief Reject a message
   * @param deliveryTag Message delivery tag
   * @param requeue Whether to requeue the message
   * @return true if successful
   */
  bool nack(uint64_t deliveryTag, bool requeue = true) noexcept;

  /**
   * @brief Start the event loop on the client's own thread (non-blocking)
   *
   * Call after connect() and after the consumers are set up. No-op when the
   * loop already runs.
   * @return false when the client is not connected
   */
  bool start() noexcept;

  /**
   * @brief Stop the event loop and join its thread (idempotent)
   *
   * disconnect() and the destructor call it.
   */
  void stop() noexcept;

  bool isRunning() const noexcept;

  /// The connection's name (its resources.rabbitmq name).
  const std::string& name() const noexcept;

private:
  // What declareExchange, declareQueue, bindQueue and consume asked for, declared again on every new
  // connection.
  struct ExchangeDeclaration
  {
    std::string name;
    std::string type;
    bool durable;
    bool autoDelete;
  };

  struct QueueDeclaration
  {
    std::string name;
    bool durable;
    bool exclusive;
    bool autoDelete;
  };

  struct QueueBinding
  {
    std::string queue;
    std::string exchange;
    std::string routingKey;
  };

  struct Consumer
  {
    std::string queue;
    MessageCallback onMessage;
    ErrorCallback onError;
    bool autoAck;
  };

  // A publish handed to the loop thread, and where its result goes.
  struct PendingPublish
  {
    std::string exchange;
    std::string routingKey;
    std::string message;
    bool persistent;
    std::promise<bool> taken;
  };

  // The event loop, run by loopThread_ until stop(): it runs the handed publishes, then sleeps in
  // libevent until there is work: the socket has something for AMQP-CPP (a confirm, a delivery), a
  // publish or stop() woke it (wake()), or the settings' loop_pause passed (a lost channel, a due
  // reconnect). Nothing spins: an idle connection wakes once per loop_pause.
  void eventLoop() noexcept;

  // The loop's wake-up: a socket pair whose read end and a loop_pause timer are events of the loop
  // (connect()), and their teardown (disconnect()).
  bool openWake() noexcept;
  void closeWake() noexcept;

  // Wakes the loop from any thread: one byte on the wake socket (a full socket is a wake-up pending already).
  void wake() noexcept;

  // The publish itself, on the thread that may call AMQP-CPP: its delivery tag on the current
  // channel (what the broker's confirm names), or 0 when it wasn't sent.
  std::uint64_t publishNow(const std::string& exchange, const std::string& routingKey, const std::string& message, bool persistent) noexcept;

  // The broker confirmed (taken) or refused the publish `deliveryTag`, or every one up to it.
  void confirm(std::uint64_t deliveryTag, bool multiple, bool taken) noexcept;

  // Answers false to every publish still waiting for its confirm (its channel is gone).
  void failUnconfirmed() noexcept;

  // Runs the publishes handed so far, on the loop thread.
  void runPendingPublishes() noexcept;

  // Answers false to the publishes still waiting (the loop stopped).
  void failPendingPublishes() noexcept;

  // A new connection and its channel from the settings (connect(), and every reconnect on the loop
  // thread); the channel's callbacks act only while it is the current one (channelGeneration_).
  bool openChannel() noexcept;

  // On the loop thread: a lost channel is replaced once its backoff is over, and every declaration
  // made again.
  void reconnectIfDue() noexcept;

  // Declares again everything declared so far, on the current channel.
  void declareAll() noexcept;

  // The declarations themselves, on the current channel.
  bool applyExchange(const ExchangeDeclaration& exchange) noexcept;
  bool applyQueue(const QueueDeclaration& queue) noexcept;
  bool applyBinding(const QueueBinding& binding) noexcept;
  bool applyConsumer(const Consumer& consumer) noexcept;

  std::string name_;
  RmqSettings::CPtr settings_;

  struct event_base* eventBase_;
  std::unique_ptr<AMQP::LibEventHandler> handler_;
  std::unique_ptr<AMQP::TcpConnection> connection_;
  std::unique_ptr<AMQP::TcpChannel> channel_;

  bool connected_;
  std::atomic<bool> channelOpen_;
  std::atomic<bool> running_;
  std::thread loopThread_;
  std::atomic<std::thread::id> loopThreadId_; // set by the loop thread itself, so no caller reads loopThread_ while start() assigns it
  std::mutex mutex_;

  std::deque<std::shared_ptr<PendingPublish>> pending_;
  std::mutex pendingMutex_;

  // The wake-up (openWake()): wakeSockets_ is libevent's socket pair, the loop reading the first and
  // wake() writing the second; -1 when closed.
  std::array<evutil_socket_t, 2> wakeSockets_;
  struct event* wakeEvent_;
  struct event* tickEvent_;

  std::vector<ExchangeDeclaration> exchanges_;
  std::vector<QueueDeclaration> queues_;
  std::vector<QueueBinding> bindings_;
  std::vector<Consumer> consumers_;
  std::mutex declarationsMutex_;

  // The current channel's number: a callback of an older channel finds it changed and does nothing.
  std::atomic<std::uint64_t> channelGeneration_;
  // Only the loop thread reads and writes these once it runs.
  std::chrono::steady_clock::time_point nextReconnect_;
  std::chrono::milliseconds reconnectBackoff_;
  std::uint32_t reconnectAttempts_;
  std::uint64_t publishedTag_;                                           // the current channel's last delivery tag
  std::map<std::uint64_t, std::shared_ptr<PendingPublish>> unconfirmed_; // by delivery tag
};

} // namespace boxpp
