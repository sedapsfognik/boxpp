#pragma once

#include "generated/cpp/models/core/PostingOutcome.hpp"
#include "generated/cpp/models/rmq/EntryPosted.hpp"

#include <string>

#include <boxpp/service/rmq/RmqResult.hpp>

namespace ledger_service
{

// A posting's outcome as a RabbitMQ answer: an EntryPosted to publish; a refused event is nacked
// (it needs a person, not a retry loop); an Unavailable one is requeued (postings are idempotent,
// so it is safe to deliver again).
boxpp::RmqResult<EntryPosted> rmqAnswerOf(const PostingOutcome& outcome, const std::string& idempotencyKey) noexcept;

} // namespace ledger_service
