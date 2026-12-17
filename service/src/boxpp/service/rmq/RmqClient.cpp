#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <map>
#include <sstream>
#include <stdexcept>

#include <boxpp/service/rmq/RmqClient.hpp>
#include <event2/util.h>
#include <spdlog/spdlog.h>
#include <sys/socket.h>

namespace boxpp
{

namespace
{

// libevent's callback for the wake socket's read end: reads what wake() wrote, so the loop can sleep again.
void drainWake(const evutil_socket_t socket, const short events, void* argument) noexcept
{
  static_cast<void>(events);
  static_cast<void>(argument);
  std::array<char, 64> bytes{};
  while (recv(socket, bytes.data(), bytes.size(), 0) > 0)
  {
  }
}

// libevent's callback for the loop_pause timer: firing is all it is for (it ends the loop's sleep).
void tick(const evutil_socket_t socket, const short events, void* argument) noexcept
{
  static_cast<void>(socket);
  static_cast<void>(events);
  static_cast<void>(argument);
}

void freeEvent(struct event*& event) noexcept
{
  if (event)
  {
    event_free(event);
    event = nullptr;
  }
}

} // namespace

RmqClient::RmqClient(std::string name, RmqSettings::CPtr settings) noexcept
  : name_(std::move(name))
  , settings_(std::move(settings))
  , eventBase_(nullptr)
  , connected_(false)
  , channelOpen_(false)
  , running_(false)
  , wakeSockets_({-1, -1})
  , wakeEvent_(nullptr)
  , tickEvent_(nullptr)
  , channelGeneration_(0)
  , reconnectBackoff_(settings_->reconnect_first_backoff())
  , reconnectAttempts_(0)
  , publishedTag_(0)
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

    if (!openWake())
    {
      spdlog::error("[rmq] '{}': the event loop's wake-up couldn't be made", name_);
      return false;
    }

    handler_ = std::make_unique<AMQP::LibEventHandler>(eventBase_);
    if (!openChannel())
    {
      return false;
    }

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

bool RmqClient::openChannel() noexcept
{
  try // nothrow: AMQP-CPP
  {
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
    const std::uint64_t generation = channelGeneration_.fetch_add(1) + 1;
    connection_                    = std::make_unique<AMQP::TcpConnection>(handler_.get(), brokerAddress);

    // The broker closes the channel on a channel-level error (a publish to an exchange that doesn't
    // exist, …), and it closes with the connection (a broker restart, a refused connection); consumers
    // on it stop and publish() answers false until the loop thread opens a new one. Never silently.
    channel_      = std::make_unique<AMQP::TcpChannel>(connection_.get());
    channelOpen_  = true;
    publishedTag_ = 0;

    // Confirm mode: the broker acks (or nacks) every publish on this channel by its delivery tag,
    // counted from 1 (publishNow); what waits for one is in unconfirmed_.
    channel_->confirmSelect()
      .onAck(
        [this, generation](const std::uint64_t deliveryTag, const bool multiple)
        {
          if (generation == channelGeneration_)
          {
            confirm(deliveryTag, multiple, /*taken=*/true);
          }
        })
      .onNack(
        [this, generation](const std::uint64_t deliveryTag, const bool multiple, [[maybe_unused]] const bool requeue)
        {
          if (generation == channelGeneration_)
          {
            confirm(deliveryTag, multiple, /*taken=*/false);
          }
        });
    channel_->onError(
      [this, generation](const char* message)
      {
        if (generation != channelGeneration_)
        {
          return;
        }

        channelOpen_   = false;
        nextReconnect_ = std::chrono::steady_clock::now() + reconnectBackoff_;
        failUnconfirmed();
        spdlog::error("[rmq] '{}': channel closed by the broker: {}; reconnecting in {} ms", name_, message, reconnectBackoff_.count());
      });
    channel_->onReady(
      [this, generation]()
      {
        if (generation != channelGeneration_)
        {
          return;
        }

        if (reconnectAttempts_ > 0)
        {
          spdlog::info("[rmq] '{}': connected again after {} attempt(s)", name_, reconnectAttempts_);
        }

        reconnectAttempts_ = 0;
        reconnectBackoff_  = settings_->reconnect_first_backoff();
      });
    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("[rmq] '{}': failed to open a connection: {}", name_, e.what());
    return false;
  }
}

void RmqClient::reconnectIfDue() noexcept
{
  if (std::chrono::steady_clock::now() < nextReconnect_)
  {
    return;
  }

  reconnectAttempts_ += 1;
  nextReconnect_    = std::chrono::steady_clock::now() + reconnectBackoff_;
  reconnectBackoff_ = std::min(reconnectBackoff_ * 2, settings_->reconnect_max_backoff());
  spdlog::warn("[rmq] '{}': reconnecting to {}:{} (attempt {})", name_, settings_->host(), settings_->port(), reconnectAttempts_);

  failUnconfirmed();
  try // nothrow: AMQP-CPP
  {
    channel_.reset();
    if (connection_)
    {
      connection_->close(/*immediate=*/true);
      connection_.reset();
    }
  }
  catch (const std::exception& e)
  {
    spdlog::error("[rmq] '{}': error closing the lost connection: {}", name_, e.what());
  }

  if (openChannel())
  {
    declareAll();
  }
}

void RmqClient::declareAll() noexcept
{
  std::vector<ExchangeDeclaration> exchanges;
  std::vector<QueueDeclaration> queues;
  std::vector<QueueBinding> bindings;
  std::vector<Consumer> consumers;
  {
    const std::lock_guard<std::mutex> lock(declarationsMutex_);
    exchanges = exchanges_;
    queues    = queues_;
    bindings  = bindings_;
    consumers = consumers_;
  }

  for (const ExchangeDeclaration& exchange : exchanges)
  {
    applyExchange(exchange);
  }

  for (const QueueDeclaration& queue : queues)
  {
    applyQueue(queue);
  }

  for (const QueueBinding& binding : bindings)
  {
    applyBinding(binding);
  }

  for (const Consumer& consumer : consumers)
  {
    applyConsumer(consumer);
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
    channelGeneration_.fetch_add(1);
    channelOpen_ = false;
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
    closeWake();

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

  const ExchangeDeclaration exchange{
    .name       = name,
    .type       = type,
    .durable    = durable,
    .autoDelete = autoDelete,
  };
  {
    const std::lock_guard<std::mutex> lock(declarationsMutex_);
    const bool known = std::any_of(exchanges_.begin(),
                                   exchanges_.end(),
                                   [&name](const ExchangeDeclaration& declared)
                                   {
                                     return declared.name == name;
                                   });
    if (!known)
    {
      exchanges_.push_back(exchange);
    }
  }

  return applyExchange(exchange);
}

bool RmqClient::applyExchange(const ExchangeDeclaration& exchange) noexcept
{
  try // nothrow: AMQP-CPP
  {
    const std::string& type               = exchange.type;
    const AMQP::ExchangeType exchangeType = type == "direct" ? AMQP::direct : type == "topic" ? AMQP::topic : type == "headers" ? AMQP::headers : AMQP::fanout;

    // AMQP-CPP takes its flags as an int
    const std::int32_t flags = (exchange.durable ? AMQP::durable : 0) | (exchange.autoDelete ? AMQP::autodelete : 0);

    channel_->declareExchange(exchange.name, exchangeType, flags)
      .onSuccess(
        [name = exchange.name]()
        {
          spdlog::info("Exchange '{}' declared", name);
        })
      .onError(
        [name = exchange.name](const char* message)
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

  const QueueDeclaration queue{
    .name       = name,
    .durable    = durable,
    .exclusive  = exclusive,
    .autoDelete = autoDelete,
  };
  {
    const std::lock_guard<std::mutex> lock(declarationsMutex_);
    queues_.push_back(queue);
  }

  return applyQueue(queue) ? name : "";
}

bool RmqClient::applyQueue(const QueueDeclaration& queue) noexcept
{
  try // nothrow: AMQP-CPP
  {
    // AMQP-CPP takes its flags as an int
    const std::int32_t flags = (queue.durable ? AMQP::durable : 0) | (queue.exclusive ? AMQP::exclusive : 0) | (queue.autoDelete ? AMQP::autodelete : 0);

    // AMQP-CPP is asynchronous: the callbacks run later on the event-loop
    // thread, after this function has returned, so they capture by value only.
    channel_->declareQueue(queue.name, flags)
      .onSuccess(
        [name = queue.name](const std::string& resultName, uint32_t messageCount, uint32_t consumerCount)
        {
          spdlog::info("Queue '{}' declared ({} messages, {} consumers)", resultName.empty() ? name : resultName, messageCount, consumerCount);
        })
      .onError(
        [name = queue.name](const char* message)
        {
          spdlog::error("Failed to declare queue '{}': {}", name, message);
        });

    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Exception declaring queue: {}", e.what());
    return false;
  }
}

bool RmqClient::bindQueue(const std::string& queue, const std::string& exchange, const std::string& routingKey) noexcept
{
  if (!connected_ || !channel_)
  {
    spdlog::error("Not connected to RabbitMQ");
    return false;
  }

  const QueueBinding binding{
    .queue      = queue,
    .exchange   = exchange,
    .routingKey = routingKey,
  };
  {
    const std::lock_guard<std::mutex> lock(declarationsMutex_);
    bindings_.push_back(binding);
  }

  return applyBinding(binding);
}

bool RmqClient::applyBinding(const QueueBinding& binding) noexcept
{
  try // nothrow: AMQP-CPP
  {
    channel_->bindQueue(binding.exchange, binding.queue, binding.routingKey)
      .onSuccess(
        [binding]()
        {
          spdlog::info("Queue '{}' bound to exchange '{}' with routing key '{}'", binding.queue, binding.exchange, binding.routingKey);
        })
      .onError(
        [binding](const char* message)
        {
          spdlog::error("Failed to bind queue '{}' to exchange '{}': {}", binding.queue, binding.exchange, message);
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
  // channel_ itself is the loop thread's (a reconnect replaces it): only the atomic channelOpen_ is read here.
  if (!connected_)
  {
    spdlog::error("Not connected to RabbitMQ");
    return false;
  }

  if (!channelOpen_)
  {
    spdlog::error("[rmq] '{}': the channel is closed; not published to '{}'", name_, exchange);
    return false;
  }

  // Before start() nothing else calls AMQP-CPP, and on the loop thread (a consumer's response) the call
  // is already where it belongs; neither can wait for the confirm, which only the running loop reads.
  if (!running_ || std::this_thread::get_id() == loopThreadId_.load())
  {
    return publishNow(exchange, routingKey, message, persistent) != 0;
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

  wake();
  if (taken.wait_for(settings_->publish_timeout()) != std::future_status::ready)
  {
    spdlog::error("[rmq] '{}': no confirm of a publish to '{}' within {} ms", name_, exchange, settings_->publish_timeout().count());
    return false;
  }

  return taken.get();
}

std::uint64_t RmqClient::publishNow(const std::string& exchange, const std::string& routingKey, const std::string& message, const bool persistent) noexcept
{
  if (!channel_ || !channelOpen_)
  {
    return 0;
  }

  try // nothrow: AMQP-CPP
  {
    AMQP::Envelope envelope(message.data(), message.size());

    if (persistent)
    {
      envelope.setDeliveryMode(2); // persistent
    }

    // false when AMQP-CPP refuses it (the channel is no longer usable): nothing went out, no tag
    const bool sent = channel_->publish(exchange, routingKey, envelope);
    if (!sent || !channelOpen_)
    {
      return 0;
    }

    publishedTag_ += 1;
    spdlog::debug("Published message to exchange '{}' with routing key '{}'", exchange, routingKey);
    return publishedTag_;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Exception publishing message: {}", e.what());
    return 0;
  }
}

std::string RmqClient::consume(const std::string& queue, const MessageCallback onMessage, const ErrorCallback onError, const bool autoAck) noexcept
{
  if (!connected_ || !channel_)
  {
    spdlog::error("Not connected to RabbitMQ");
    return "";
  }

  const Consumer consumer{
    .queue     = queue,
    .onMessage = onMessage,
    .onError   = onError,
    .autoAck   = autoAck,
  };
  {
    const std::lock_guard<std::mutex> lock(declarationsMutex_);
    consumers_.push_back(consumer);
  }

  return applyConsumer(consumer) ? queue : ""; // the broker's consumer tag comes later, in onSuccess
}

bool RmqClient::applyConsumer(const Consumer& consumer) noexcept
{
  try // nothrow: AMQP-CPP
  {
    const std::int32_t flags = consumer.autoAck ? AMQP::noack : 0;

    AMQP::DeferredConsumer& deferred = channel_->consume(consumer.queue, flags);

    deferred.onReceived(
      [onMessage = consumer.onMessage](const AMQP::Message& message, uint64_t deliveryTag, [[maybe_unused]] bool redelivered)
      {
        const std::string body(message.body(), message.bodySize());
        const std::string routingKey = message.routingkey();

        if (onMessage)
        {
          onMessage(body, routingKey, deliveryTag);
        }
      });

    deferred.onSuccess(
      [queue = consumer.queue](const std::string& consumerTag)
      {
        spdlog::info("Started consuming from queue '{}' with tag '{}'", queue, consumerTag);
      });

    if (consumer.onError)
    {
      deferred.onError(
        [onError = consumer.onError](const char* message)
        {
          onError(std::string(message));
        });
    }

    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Exception starting consumer: {}", e.what());
    return false;
  }
}

bool RmqClient::cancelConsume(const std::string& consumerTag) noexcept
{
  if (!connected_ || !channel_)
  {
    spdlog::error("Not connected to RabbitMQ");
    return false;
  }

  {
    // consume() answers the queue's name as its tag: a cancelled consumer isn't declared again.
    const std::lock_guard<std::mutex> lock(declarationsMutex_);
    consumers_.erase(std::remove_if(consumers_.begin(),
                                    consumers_.end(),
                                    [&consumerTag](const Consumer& consumer)
                                    {
                                      return consumer.queue == consumerTag;
                                    }),
                     consumers_.end());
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
  wake();
  loopThread_.join();
  failPendingPublishes();
  failUnconfirmed();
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
    // A channel AMQP-CPP no longer finds usable is lost even when no error was reported for it.
    if (channelOpen_ && channel_ && !channel_->usable())
    {
      channelOpen_   = false;
      nextReconnect_ = std::chrono::steady_clock::now() + reconnectBackoff_;
      failUnconfirmed();
      spdlog::error("[rmq] '{}': the channel is no longer usable; reconnecting in {} ms", name_, reconnectBackoff_.count());
    }

    if (!channelOpen_)
    {
      reconnectIfDue();
    }

    runPendingPublishes();

    // Sleeps until the socket, wake() or the loop_pause timer has something, and runs it. A publish
    // handed before this call finds its byte on the wake socket, so it isn't missed.
    event_base_loop(eventBase_, EVLOOP_ONCE);
  }

  spdlog::info("[rmq] '{}' event loop stopped", name_);
}

bool RmqClient::openWake() noexcept
{
  if (evutil_socketpair(AF_UNIX, SOCK_STREAM, 0, wakeSockets_.data()) != 0)
  {
    return false;
  }

  evutil_make_socket_nonblocking(wakeSockets_.at(0));
  evutil_make_socket_nonblocking(wakeSockets_.at(1));
  wakeEvent_ = event_new(eventBase_, wakeSockets_.at(0), EV_READ | EV_PERSIST, drainWake, nullptr);
  tickEvent_ = event_new(eventBase_, -1, EV_PERSIST, tick, nullptr);
  if (!wakeEvent_ || !tickEvent_)
  {
    return false;
  }

  const std::int64_t pauseMs = settings_->loop_pause().count();
  const timeval period{
    .tv_sec  = static_cast<time_t>(pauseMs / 1000),
    .tv_usec = static_cast<suseconds_t>((pauseMs % 1000) * 1000),
  };
  return event_add(wakeEvent_, nullptr) == 0 && event_add(tickEvent_, &period) == 0;
}

void RmqClient::closeWake() noexcept
{
  freeEvent(wakeEvent_);
  freeEvent(tickEvent_);
  for (evutil_socket_t& socket : wakeSockets_)
  {
    if (socket >= 0)
    {
      evutil_closesocket(socket);
      socket = -1;
    }
  }
}

void RmqClient::wake() noexcept
{
  const evutil_socket_t socket = wakeSockets_.at(1);
  if (socket < 0)
  {
    return;
  }

  const char byte = 1;
  send(socket, &byte, 1, MSG_NOSIGNAL);
}

void RmqClient::runPendingPublishes() noexcept
{
  // Most turns hand nothing: no deque is made for them (an empty std::deque allocates).
  std::unique_lock<std::mutex> lock(pendingMutex_);
  if (pending_.empty())
  {
    return;
  }

  std::deque<std::shared_ptr<PendingPublish>> handed;
  handed.swap(pending_);
  lock.unlock();

  for (const std::shared_ptr<PendingPublish>& pending : handed)
  {
    const std::uint64_t deliveryTag = publishNow(pending->exchange, pending->routingKey, pending->message, pending->persistent);
    if (deliveryTag == 0)
    {
      pending->taken.set_value(false);
    }
    else
    {
      unconfirmed_.insert_or_assign(deliveryTag, pending);
    }
  }
}

void RmqClient::confirm(const std::uint64_t deliveryTag, const bool multiple, const bool taken) noexcept
{
  if (!multiple)
  {
    const auto confirmed = unconfirmed_.find(deliveryTag);
    if (confirmed != unconfirmed_.end())
    {
      confirmed->second->taken.set_value(taken);
      unconfirmed_.erase(confirmed);
    }

    return;
  }

  // Every publish up to deliveryTag (those of the loop thread itself wait for nothing: not in the map).
  const auto end = unconfirmed_.upper_bound(deliveryTag);
  for (auto confirmed = unconfirmed_.begin(); confirmed != end; ++confirmed)
  {
    confirmed->second->taken.set_value(taken);
  }

  unconfirmed_.erase(unconfirmed_.begin(), end);
}

void RmqClient::failUnconfirmed() noexcept
{
  for (const auto& [deliveryTag, pending] : unconfirmed_)
  {
    pending->taken.set_value(false);
  }

  unconfirmed_.clear();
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
