#pragma once

#include <amqpcpp.h>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <thread>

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
 */
class RmqClient
{
public:
  using MessageCallback = std::function<void(const std::string& message, const std::string& routingKey, uint64_t deliveryTag)>;
  using ErrorCallback   = std::function<void(const std::string& error)>;

  explicit RmqClient(RmqSettings::CPtr settings);
  ~RmqClient();

  RmqClient(const RmqClient&)            = delete;
  RmqClient& operator=(const RmqClient&) = delete;

  /**
   * @brief Connect to RabbitMQ server
   * @return true if connection successful, false otherwise
   */
  bool connect();

  /**
   * @brief Disconnect from RabbitMQ server
   */
  void disconnect();

  /**
   * @brief Check if connected to RabbitMQ
   */
  bool isConnected() const;

  /**
   * @brief Declare an exchange
   * @param name Exchange name
   * @param type Exchange type (direct, fanout, topic, headers)
   * @param durable Whether the exchange survives broker restart
   * @param autoDelete Whether the exchange is deleted when no longer used
   * @return true if successful
   */
  bool declareExchange(const std::string& name, const std::string& type = "topic", bool durable = true, bool autoDelete = false);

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
  std::string declareQueue(const std::string& name = "", bool durable = true, bool exclusive = false, bool autoDelete = false);

  /**
   * @brief Bind a queue to an exchange
   * @param queue Queue name
   * @param exchange Exchange name
   * @param routingKey Routing key pattern
   * @return true if successful
   */
  bool bindQueue(const std::string& queue, const std::string& exchange, const std::string& routingKey);

  /**
   * @brief Publish a message to an exchange
   * @param exchange Exchange name
   * @param routingKey Routing key
   * @param message Message content
   * @param persistent Whether the message survives broker restart
   * @return true if successful
   */
  bool publish(const std::string& exchange, const std::string& routingKey, const std::string& message, bool persistent = true);

  /**
   * @brief Start consuming messages from a queue
   * @param queue Queue name
   * @param onMessage Callback for received messages
   * @param onError Callback for errors
   * @param autoAck Whether to automatically acknowledge messages
   * @return Consumer tag (empty on failure)
   */
  std::string consume(const std::string& queue, MessageCallback onMessage, ErrorCallback onError = nullptr, bool autoAck = false);

  /**
   * @brief Stop consuming messages
   * @param consumerTag Consumer tag returned by consume()
   * @return true if successful
   */
  bool cancelConsume(const std::string& consumerTag);

  /**
   * @brief Acknowledge a message
   * @param deliveryTag Message delivery tag
   * @param multiple Acknowledge all messages up to and including this one
   * @return true if successful
   */
  bool ack(uint64_t deliveryTag, bool multiple = false);

  /**
   * @brief Reject a message
   * @param deliveryTag Message delivery tag
   * @param requeue Whether to requeue the message
   * @return true if successful
   */
  bool nack(uint64_t deliveryTag, bool requeue = true);

  /**
   * @brief Start the event loop on the client's own thread (non-blocking)
   *
   * Call after connect() and after the consumers are set up. No-op when the
   * loop already runs.
   * @return false when the client is not connected
   */
  bool start();

  /**
   * @brief Stop the event loop and join its thread (idempotent)
   *
   * disconnect() and the destructor call it.
   */
  void stop();

  bool isRunning() const;

private:
  // The event loop, run by loopThread_ until stop().
  void eventLoop();

  RmqSettings::CPtr settings_;

  struct event_base* eventBase_;
  std::unique_ptr<AMQP::LibEventHandler> handler_;
  std::unique_ptr<AMQP::TcpConnection> connection_;
  std::unique_ptr<AMQP::TcpChannel> channel_;

  bool connected_;
  std::atomic<bool> running_;
  std::thread loopThread_;
  std::mutex mutex_;
};

} // namespace boxpp
