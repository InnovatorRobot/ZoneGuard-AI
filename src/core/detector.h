#ifndef ZoneGuardAI_CORE_DETECTOR_H_
#define ZoneGuardAI_CORE_DETECTOR_H_

#include <cstdint>
#include <memory>
#include <string>

#include <onnxruntime_cxx_api.h>
#include <opencv2/opencv.hpp>

#include "core/turned.h"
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
 * With `also_turned` in the manifest, turned copies are searched too. To save time, each
 * picture is only searched from one side: the one that showed somebody last, and now and
 * then another, in case somebody else is there. The tracker keeps people meanwhile.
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

    /**
     * Detect people in a BGR frame; boxes are in original-frame coords. Call it for one
     * picture after the other: it remembers from which side people were found.
     */
    Detections detect(cv::Mat const& bgr);

    /** True when the last call failed inside the model (not just "found nobody"). */
    bool lastRunFailed() const { return last_run_failed_; }

 private:
    /** Adds the people in `bgr` to `found`. */
    void look(cv::Mat const& bgr, Detections& found);
    Side chooseSide();

    Ort::Env env_;
    Ort::SessionOptions session_options_;
    std::unique_ptr<Ort::Session> session_;
    bool last_run_failed_{false};

    std::string input_name_;
    std::string output_name_;

    // From the manifest.
    std::int32_t input_size_{0};
    std::int32_t person_class_{0};
    float conf_threshold_{0.0F};  // below this nothing is reported
    float sure_threshold_{0.0F};  // below this it is doubtful
    float nms_threshold_{0.0F};
    bool also_turned_{false};

    Side good_side_{Side::Upright};  // showed somebody last
    bool has_good_side_{false};
    std::size_t pictures_{0U};
    std::size_t next_side_{0U};  // in the round through all sides
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_DETECTOR_H_
