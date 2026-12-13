#include <boxpp/model/IModel.hpp>

namespace boxpp
{

IModel::~IModel() noexcept = default;

IModel::IModel() noexcept = default;

IModel::IModel(const IModel& other) noexcept = default;

IModel::IModel(IModel&& other) noexcept = default;

IModel& IModel::operator=(const IModel& other) noexcept = default;

IModel& IModel::operator=(IModel&& other) noexcept = default;

} // namespace boxpp
