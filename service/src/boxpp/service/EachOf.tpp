#pragma once

#include <boxpp/service/EachOf.hpp>

namespace boxpp
{

template<typename Service, typename Model, typename Answer>
std::vector<Answer>
eachOf(Service& service, const std::vector<std::shared_ptr<Model>>& items, Answer (Service::*answerItem)(const Model& item) noexcept) noexcept
{
  std::vector<Answer> answers;
  answers.reserve(items.size());
  for (const std::shared_ptr<Model>& item : items)
  {
    answers.push_back(item ? (service.*answerItem)(*item) : service.emptyItemAnswer());
  }

  return answers;
}

} // namespace boxpp
