#pragma once
#include "Supports.hpp"
namespace cad::geometry {
SupportResult evaluateModeling(const model::SupportDefinition &definition,
                               const QCborArray &intents, const SupportBuild &build = {},
                               const exchange::Control &control = {}, QString inspectOwner = {},
                               QString inspectPath = {}, int inspectSlot = -1,
                               std::shared_ptr<const FormerStages> former = {});
} // namespace cad::geometry
