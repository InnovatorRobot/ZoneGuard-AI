#ifndef ZoneGuardAI_CORE_DETECTOR_H_
#define ZoneGuardAI_CORE_DETECTOR_H_

#include <cstdint>
#include <memory>
#include <string>

#include <onnxruntime_cxx_api.h>
#include <opencv2/opencv.hpp>

#include "core/types.h"

namespace ZoneGuardAI
{
namespace Core
{
/**
 * Finds people with a YOLOX model on ONNX Runtime.
 *
 * The picture is scaled to fit into the upper left corner of the square input; the
 * rest is grey. The model looks at a grid of cells, in three sizes, and reports for
 * each cell a box, how certain it is that there is something, and what it is.
 *
 * Such models mostly learned from people who stand or sit and miss most who lie down.
 * With `also_turned` in the manifest, a turned copy of the picture is searched too.
 */
class Detector
{
 public:
    Detector();
    ~Detector();

    Detector(Detector const&)            = delete;
    Detector& operator=(Detector const&) = delete;

    /**
     * Load an ONNX model with the sizes and limits of its manifest. Throws a
     * ModelError when it cannot be used; then no model is loaded.
     */
    void load(std::string const& onnxPath);

    bool isLoaded() const { return session_ != nullptr; }

    /** Detect people in a BGR frame; boxes are in original-frame coords. */
    Detections detect(cv::Mat const& bgr);

    /** True when the last call failed inside the model (not just "found nobody"). */
    bool lastRunFailed() const { return last_run_failed_; }

 private:
    /** Adds the people in `bgr` to `found`. */
    void look(cv::Mat const& bgr, Detections& found);

    Ort::Env env_;
    Ort::SessionOptions session_options_;
    std::unique_ptr<Ort::Session> session_;
    bool last_run_failed_{false};

    std::string input_name_;
    std::string output_name_;

    // From the manifest.
    std::int32_t input_size_{0};
    std::int32_t person_class_{0};
    float conf_threshold_{0.0F};
    float nms_threshold_{0.0F};
    bool also_turned_{false};

    bool turn_clockwise_{false};  // the direction of the last turned copy
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_DETECTOR_H_
