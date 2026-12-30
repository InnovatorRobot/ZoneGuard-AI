#ifndef ZoneGuardAI_CORE_BOXES_H_
#define ZoneGuardAI_CORE_BOXES_H_

#include <algorithm>

namespace ZoneGuardAI
{
namespace Core
{
// For every type with the corners x1, y1, x2 and y2.

template <typename Box>
float area(Box const& box)
{
    return std::max(0.0F, box.x2 - box.x1) * std::max(0.0F, box.y2 - box.y1);
}

/** The shared part of two boxes, as a share of the area both cover: 0 to 1. */
template <typename Box>
float boxOverlap(Box const& lhs, Box const& rhs)
{
    float const width{std::min(lhs.x2, rhs.x2) - std::max(lhs.x1, rhs.x1)};
    float const height{std::min(lhs.y2, rhs.y2) - std::max(lhs.y1, rhs.y1)};
    float const intersection{std::max(0.0F, width) * std::max(0.0F, height)};
    float const joined{area(lhs) + area(rhs) - intersection};
    return joined > 0.0F ? intersection / joined : 0.0F;
}

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_BOXES_H_
