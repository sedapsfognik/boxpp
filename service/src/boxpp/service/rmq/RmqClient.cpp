#include <chrono>
#include <cstdint>
#include <sstream>
#include <stdexcept>

#include <boxpp/service/rmq/RmqClient.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

RmqClient::RmqClient(std::string name, RmqSettings::CPtr settings) noexcept
  : name_(std::move(name))
  , settings_(std::move(settings))
  , eventBase_(nullptr)
  , connected_(false)
  , channelOpen_(false)
  , running_(false)
{
}

RmqClient::~RmqClient() noexcept
{
  disconnect();
}

bool RmqClient::connect() noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);

  if (connected_)
  {
    spdlog::warn("RabbitMQ already connected");
    return true;
  }

  try // nothrow: AMQP-CPP
  {
    // Create event base for libevent
    eventBase_ = event_base_new();
    if (!eventBase_)
    {
      spdlog::error("Failed to create event base");
      return false;
    }

    // Create handler and connection
    handler_ = std::make_unique<AMQP::LibEventHandler>(eventBase_);

    // Build connection address
    std::ostringstream address;
    address << "amqp://";
    if (!settings_->username().empty())
    {
      address << settings_->username();
      if (!settings_->password().empty())
      {
        address << ":" << settings_->password();
      }

      address << "@";
    }

    address << settings_->host() << ":" << settings_->port();
    if (!settings_->vhost().empty() && settings_->vhost() != "/")
    {
      address << "/" << settings_->vhost();
    }

    const AMQP::Address brokerAddress(address.str());
    connection_ = std::make_unique<AMQP::TcpConnection>(handler_.get(), brokerAddress);

    // Create channel. The broker closes it on a channel-level error (a publish to
    // an exchange that doesn't exist, …), and it closes with the connection; consumers
    // on it stop and publish() answers false from then on. Never silently.
    channel_     = std::make_unique<AMQP::TcpChannel>(connection_.get());
    channelOpen_ = true;
    channel_->onError(
      [this](const char* message)
      {
        channelOpen_ = false;
        spdlog::error("[rmq] '{}': channel closed by the broker: {}", name_, message);
      });

    spdlog::info("Connecting to RabbitMQ at {}:{}", settings_->host(), settings_->port());
    connected_ = true;

    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Failed to connect to RabbitMQ: {}", e.what());
    return false;
  }
}

void RmqClient::disconnect() noexcept
{
  // Stop and join the loop before taking the lock: a consumer still running
  // on the loop thread may call into the client.
  stop();

  const std::lock_guard<std::mutex> lock(mutex_);

  if (!connected_)
  {
    return;
  }

  try // nothrow: AMQP-CPP
  {
    if (channel_)
    {
      channel_->close();
      channel_.reset();
    }

    if (connection_)
    {
      connection_->close();
      connection_.reset();
    }

    handler_.reset();

    if (eventBase_)
    {
      event_base_free(eventBase_);
      eventBase_ = nullptr;
    }

    connected_ = false;
    spdlog::info("Disconnected from RabbitMQ");
  }
  catch (const std::exception& e)
  {
    spdlog::error("Error during RabbitMQ disconnect: {}", e.what());
  }
}

bool RmqClient::isConnected() const noexcept
{
  return connected_;
}

bool RmqClient::declareExchange(const std::string& name, const std::string& type, const bool durable, const bool autoDelete) noexcept
{
  if (!connected_ || !channel_)
  {
    spdlog::error("Not connected to RabbitMQ");
    return false;
  }

  try // nothrow: AMQP-CPP
  {
    // Convert string type to ExchangeType enum
    const AMQP::ExchangeType exchangeType = type == "direct" ? AMQP::direct : type == "topic" ? AMQP::topic : type == "headers" ? AMQP::headers : AMQP::fanout;

    // AMQP-CPP takes its flags as an int
    const std::int32_t flags = (durable ? AMQP::durable : 0) | (autoDelete ? AMQP::autodelete : 0);

    channel_->declareExchange(name, exchangeType, flags)
      .onSuccess(
        [name]()
        {
          spdlog::info("Exchange '{}' declared", name);
        })
      .onError(
        [name](const char* message)
        {
          spdlog::error("Failed to declare exchange '{}': {}", name, message);
        });

    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Exception declaring exchange: {}", e.what());
    return false;
  }
}

std::string RmqClient::declareQueue(const std::string& name, const bool durable, const bool exclusive, const bool autoDelete) noexcept
{
  if (!connected_ || !channel_)
  {
    spdlog::error("Not connected to RabbitMQ");
    return "";
  }

  try // nothrow: AMQP-CPP
  {
    // AMQP-CPP takes its flags as an int
    const std::int32_t flags = (durable ? AMQP::durable : 0) | (exclusive ? AMQP::exclusive : 0) | (autoDelete ? AMQP::autodelete : 0);

    // AMQP-CPP is asynchronous: the callbacks run later on the event-loop
    // thread, after this function has returned, so they capture by value only.
    channel_->declareQueue(name, flags)
      .onSuccess(
        [name](const std::string& resultName, uint32_t messageCount, uint32_t consumerCount)
        {
          spdlog::info("Queue '{}' declared ({} messages, {} consumers)", resultName.empty() ? name : resultName, messageCount, consumerCount);
        })
      .onError(
        [name](const char* message)
        {
          spdlog::error("Failed to declare queue '{}': {}", name, message);
        });

    return name;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Exception declaring queue: {}", e.what());
    return "";
  }
}

bool RmqClient::bindQueue(const std::string& queue, const std::string& exchange, const std::string& routingKey) noexcept
{
  if (!connected_ || !channel_)
  {
    spdlog::error("Not connected to RabbitMQ");
    return false;
  }

  try // nothrow: AMQP-CPP
  {
    channel_->bindQueue(exchange, queue, routingKey)
      .onSuccess(
        [queue, exchange, routingKey]()
        {
          spdlog::info("Queue '{}' bound to exchange '{}' with routing key '{}'", queue, exchange, routingKey);
        })
      .onError(
        [queue, exchange](const char* message)
        {
          spdlog::error("Failed to bind queue '{}' to exchange '{}': {}", queue, exchange, message);
        });

    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Exception binding queue: {}", e.what());
    return false;
  }
}

bool RmqClient::publish(const std::string& exchange, const std::string& routingKey, const std::string& message, const bool persistent) noexcept
{
  if (!connected_ || !channel_)
  {
    spdlog::error("Not connected to RabbitMQ");
    return false;
  }

  if (!channelOpen_)
  {
    spdlog::error("[rmq] '{}': the channel is closed; not published to '{}'", name_, exchange);
    return false;
  }

  // Before start() nothing else calls AMQP-CPP, and on the loop thread (a consumer's
  // response) the call is already where it belongs.
  if (!running_ || std::this_thread::get_id() == loopThreadId_.load())
  {
    return publishNow(exchange, routingKey, message, persistent);
  }

  const std::shared_ptr<PendingPublish> pending = std::make_shared<PendingPublish>(PendingPublish{
    .exchange   = exchange,
    .routingKey = routingKey,
    .message    = message,
    .persistent = persistent,
    .taken      = std::promise<bool>(),
  });
  std::future<bool> taken                       = pending->taken.get_future();
  {
    const std::lock_guard<std::mutex> lock(pendingMutex_);
    pending_.push_back(pending);
  }

  wake_.notify_one();
  if (taken.wait_for(publishWait_) != std::future_status::ready)
  {
    spdlog::error("[rmq] '{}': the event loop didn't take a publish to '{}' within {} ms", name_, exchange, publishWait_.count());
    return false;
  }

  return taken.get();
}

bool RmqClient::publishNow(const std::string& exchange, const std::string& routingKey, const std::string& message, const bool persistent) noexcept
{
  if (!channel_ || !channelOpen_)
  {
    return false;
  }

  try // nothrow: AMQP-CPP
  {
    AMQP::Envelope envelope(message.data(), message.size());

    if (persistent)
    {
      envelope.setDeliveryMode(2); // persistent
    }

    // false when AMQP-CPP refuses it (the channel is no longer usable)
    const bool sent = channel_->publish(exchange, routingKey, envelope);

    spdlog::debug("Published message to exchange '{}' with routing key '{}'", exchange, routingKey);
    return sent && channelOpen_;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Exception publishing message: {}", e.what());
    return false;
  }
}

std::string RmqClient::consume(const std::string& queue, const MessageCallback onMessage, const ErrorCallback onError, const bool autoAck) noexcept
{
  if (!connected_ || !channel_)
  {
    spdlog::error("Not connected to RabbitMQ");
    return "";
  }

  try // nothrow: AMQP-CPP
  {
    const std::int32_t flags = autoAck ? AMQP::noack : 0;

    AMQP::DeferredConsumer& consumer = channel_->consume(queue, flags);

    consumer.onReceived(
      [onMessage](const AMQP::Message& message, uint64_t deliveryTag, [[maybe_unused]] bool redelivered)
      {
        const std::string body(message.body(), message.bodySize());
        const std::string routingKey = message.routingkey();

        if (onMessage)
        {
          onMessage(body, routingKey, deliveryTag);
        }
      });

    consumer.onSuccess(
      [queue](const std::string& consumerTag)
      {
        spdlog::info("Started consuming from queue '{}' with tag '{}'", queue, consumerTag);
      });

    if (onError)
    {
      consumer.onError(
        [onError](const char* message)
        {
          onError(std::string(message));
        });
    }

    return queue; // the broker's consumer tag comes later, in onSuccess
  }
  catch (const std::exception& e)
  {
    spdlog::error("Exception starting consumer: {}", e.what());
    return "";
  }
}

bool RmqClient::cancelConsume(const std::string& consumerTag) noexcept
{
  if (!connected_ || !channel_)
  {
    spdlog::error("Not connected to RabbitMQ");
    return false;
  }

  try // nothrow: AMQP-CPP
  {
    channel_->cancel(consumerTag)
      .onSuccess(
        [consumerTag]()
        {
          spdlog::info("Cancelled consumer '{}'", consumerTag);
        })
      .onError(
        [consumerTag](const char* message)
        {
          spdlog::error("Failed to cancel consumer '{}': {}", consumerTag, message);
        });

    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Exception cancelling consumer: {}", e.what());
    return false;
  }
}

bool RmqClient::ack(const uint64_t deliveryTag, const bool multiple) noexcept
{
  if (!connected_ || !channel_)
  {
    spdlog::error("Not connected to RabbitMQ");
    return false;
  }

  try // nothrow: AMQP-CPP
  {
    const std::int32_t flags = multiple ? AMQP::multiple : 0;
    channel_->ack(deliveryTag, flags);
    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Exception acknowledging message: {}", e.what());
    return false;
  }
}

bool RmqClient::nack(const uint64_t deliveryTag, const bool requeue) noexcept
{
  if (!connected_ || !channel_)
  {
    spdlog::error("Not connected to RabbitMQ");
    return false;
  }

  try // nothrow: AMQP-CPP
  {
    const std::int32_t flags = requeue ? AMQP::requeue : 0;
    channel_->reject(deliveryTag, flags);
    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Exception rejecting message: {}", e.what());
    return false;
  }
}

bool RmqClient::start() noexcept
{
  if (!connected_ || !eventBase_)
  {
    spdlog::error("[rmq] '{}': start() before connect()", name_);
    return false;
  }

  if (loopThread_.joinable())
  {
    return true;
  }

  running_    = true;
  loopThread_ = std::thread(
    [this]()
    {
      eventLoop();
    });
  return true;
}

void RmqClient::stop() noexcept
{
  if (!loopThread_.joinable())
  {
    return;
  }

  running_ = false;
  wake_.notify_one();
  if (eventBase_)
  {
    event_base_loopbreak(eventBase_);
  }

  loopThread_.join();
  failPendingPublishes();
}

bool RmqClient::isRunning() const noexcept
{
  return running_;
}

const std::string& RmqClient::name() const noexcept
{
  return name_;
}

void RmqClient::eventLoop() noexcept
{
  loopThreadId_ = std::this_thread::get_id();
  spdlog::info("[rmq] '{}' event loop started", name_);
  while (running_)
  {
    runPendingPublishes();
    event_base_loop(eventBase_, EVLOOP_NONBLOCK);

    std::unique_lock<std::mutex> lock(pendingMutex_);
    wake_.wait_for(lock,
                   loopPause_,
                   [this]()
                   {
                     return !pending_.empty() || !running_;
                   });
  }

  spdlog::info("[rmq] '{}' event loop stopped", name_);
}

void RmqClient::runPendingPublishes() noexcept
{
  std::deque<std::shared_ptr<PendingPublish>> handed;
  {
    const std::lock_guard<std::mutex> lock(pendingMutex_);
    handed.swap(pending_);
  }

  for (const std::shared_ptr<PendingPublish>& pending : handed)
  {
    pending->taken.set_value(publishNow(pending->exchange, pending->routingKey, pending->message, pending->persistent));
  }
}

void RmqClient::failPendingPublishes() noexcept
{
  std::deque<std::shared_ptr<PendingPublish>> left;
  {
    const std::lock_guard<std::mutex> lock(pendingMutex_);
    left.swap(pending_);
  }

  for (const std::shared_ptr<PendingPublish>& pending : left)
  {
    pending->taken.set_value(false);
  }
}

} // namespace boxpp
