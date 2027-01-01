#ifndef ZoneGuardAI_CORE_POSE_ESTIMATOR_H_
#define ZoneGuardAI_CORE_POSE_ESTIMATOR_H_

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <onnxruntime_cxx_api.h>
#include <opencv2/opencv.hpp>

#include "core/types.h"

namespace ZoneGuardAI
{
namespace Core
{
/**
 * Finds the joints of each detected person with an RTMPose model on ONNX Runtime.
 *
 * Everybody is cut out with some space around them. For each joint the model reports
 * two rows of scores, one along the width and one along the height of the cut-out;
 * the joint is where both are highest.
 */
class PoseEstimator
{
 public:
    PoseEstimator();
    ~PoseEstimator();

    PoseEstimator(PoseEstimator const&)            = delete;
    PoseEstimator& operator=(PoseEstimator const&) = delete;

    /**
     * Load an ONNX model with the sizes and limits of its manifest. Throws a
     * ModelError when it cannot be used; then no model is loaded.
     */
    void load(std::string const& onnxPath);
    bool isLoaded() const { return session_ != nullptr; }

    /**
     * Returns one pose per detection: the joints the manifest keeps, then the neck
     * between the shoulders. A pose is empty when the model fails.
     *
     * People who are hard to recognise are looked at again as if they were lying to the
     * left or to the right, because the model learned mostly from upright people.
     */
    Poses estimate(cv::Mat const& bgr, Detections const& detections);

    /**
     * The lowest mean score that still means "a person is here". Below it, the model is
     * most likely looking at the background.
     */
    float minPersonScore() const { return min_person_score_; }

    /** True when the last call failed inside the model (not just "found nobody"). */
    bool lastRunFailed() const { return last_run_failed_; }

 private:
    Poses look(cv::Mat const& bgr, Detections const& detections);

    Ort::Env env_;
    Ort::SessionOptions session_options_;
    std::unique_ptr<Ort::Session> session_;
    bool last_run_failed_{false};

    std::string input_name_;
    std::array<std::string, 2> output_names_;

    // From the manifest.
    cv::Size input_size_{};
    std::int64_t joint_count_{0};
    std::vector<std::int32_t> keep_joints_{};
    float min_person_score_{0.0F};
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_POSE_ESTIMATOR_H_
