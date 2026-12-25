#ifndef ZoneGuardAI_CORE_PAIRING_H_
#define ZoneGuardAI_CORE_PAIRING_H_

#include <cstddef>
#include <optional>
#include <vector>

namespace ZoneGuardAI
{
namespace Core
{
/**
 * Pairs rows with columns so that the sum of the scores is as high as possible.
 *
 * `scores[row][column]` says how well the two fit. Pairs with a score of zero or
 * less are never made. Returns the column of each row, or nothing.
 */
std::vector<std::optional<std::size_t>> bestPairs(std::vector<std::vector<double>> const& scores);

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_PAIRING_H_
