#ifndef ZoneGuardAI_CORE_DUPLICATES_H_
#define ZoneGuardAI_CORE_DUPLICATES_H_

#include <vector>

#include "core/tracker.h"

namespace ZoneGuardAI
{
namespace Core
{
/**
 * Leaves one measurement per person.
 *
 * The same person can appear several times: the detector sometimes draws two
 * boxes, and every track adds the box it predicted. People who stand close
 * together also overlap, so boxes alone cannot tell the two cases apart. Two
 * detections are therefore only the same person when their skeletons match.
 *
 * A predicted box that overlaps a detection is always dropped: the detection is
 * the better measurement and continues the track.
 */
std::vector<TrackInput> removeDuplicatePeople(std::vector<TrackInput> const& inputs);

/**
 * Adds the predicted box of every track that no detection covers, so that the
 * pose model can look for people whom the detector missed.
 *
 * Predictions that repeat a detection are left out here already, because the
 * pose model costs the most time of all and would look at the person twice.
 */
void addPredictedPeople(Detections& detections, std::vector<Track> const& tracks);

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_DUPLICATES_H_
