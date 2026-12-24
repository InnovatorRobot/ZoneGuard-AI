#ifndef ZoneGuardAI_CORE_PIPELINE_H_
#define ZoneGuardAI_CORE_PIPELINE_H_

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <opencv2/opencv.hpp>

#include "core/action_recognizer.h"
#include "core/detector.h"
#include "core/fall_filter.h"
#include "core/notification.h"
#include "core/pose_estimator.h"
#include "core/tracker.h"
#include "core/zone.h"

namespace ZoneGuardAI
{
namespace Core
{
/**
 * Vision processing worker.
 *
 * Runs on its own thread, consuming frames from a single-slot "latest wins"
 * buffer so that when inference is slower than capture, intermediate frames are
 * dropped instead of piling up. For each processed frame it runs the person
 * detector + pose estimator + tracker, draws the results, and publishes outputs
 * via callbacks.
 *
 * Later milestones extend `process` with action recognition and zone checks.
 */
class Pipeline
{
 public:
    using FrameCallback = std::function<void(cv::Mat const&)>;
    using StatsCallback = std::function<void(std::int32_t, double)>;
    using AlertCallback = std::function<void(Alert const&)>;
    using HealthCallback = std::function<void(std::string const&)>;

    Pipeline();
    ~Pipeline();

    Pipeline(Pipeline const&)            = delete;
    Pipeline& operator=(Pipeline const&) = delete;

    /** Load models. `modelsDir` holds detector.onnx etc. Safe before start(). */
    bool loadModels(std::string const& modelsDir);

    /** Paths of the required models that failed to load in the last loadModels(). */
    std::vector<std::string> const& missingModels() const { return missing_models_; }

    void start();
    void stop();

    /**
     * Forget all tracks, fall states and past alerts, and drop a waiting frame.
     * Call when the video changes. Thread-safe; frames submitted afterwards are
     * processed with a clean state.
     */
    void reset();

    /** Submit a BGR frame (deep-copied by the caller). Thread-safe; drops old. */
    void submit(cv::Mat const& bgrFrame);

    /**
     * Frame buffering policy. When `drop` is true (default) the pipeline keeps
     * only the latest frame and drops anything the worker cannot keep up with
     * (correct for live cameras). When false it applies backpressure so every
     * submitted frame is processed (no drop) - used for video files so the
     * tracker sees small inter-frame motion, matching the reference's
     * CamLoader_Q which processes every frame.
     */
    void setDropOldFrames(bool drop);

    void setFrameCallback(FrameCallback callback);
    void setStatsCallback(StatsCallback callback);

    /**
     * Invoked (on the worker thread) when a model starts failing repeatedly,
     * with a description, and again with an empty string once it recovers.
     */
    void setHealthCallback(HealthCallback callback);

    /**
     * Replace the monitoring zones. Thread-safe; safe to call while running.
     * An empty list monitors the full frame.
     */
    void setZones(std::vector<Zone> zones);

    /** Change when a fall is confirmed. Thread-safe; safe to call while running. */
    void setFallSettings(FallSettings const& settings);

    /** Snapshot of the current monitoring zones. Thread-safe. */
    std::vector<Zone> zones() const;

    /** Invoked (on the worker thread) for each dispatched alert. */
    void setAlertCallback(AlertCallback callback);

    /** Register an extra alert sink (e.g. a webhook). Thread-safe. */
    void addAlertSink(NotificationClient::Sink sink);

    /** Cooldown between repeated alerts for the same track+zone (ms). */
    void setAlertCooldownMs(std::int64_t cooldownMs);

 private:
    void run();
    cv::Mat process(cv::Mat const& bgr, std::int32_t& numDetections, double& inferenceMs);
    void updateHealth(std::string const& failedStage,
                      std::vector<std::string> const& succeededStages);

    Detector detector_;
    bool detector_loaded_{false};
    PoseEstimator pose_estimator_;
    bool pose_loaded_{false};
    static Tracker makeTracker() { return Tracker{0.7F, 30, 3, 30}; }
    Tracker tracker_{makeTracker()};
    ActionRecognizer action_recognizer_;
    bool action_loaded_{false};
    std::vector<std::string> missing_models_{};

    // Worker-thread only: consecutive failed frames and the reported state.
    std::int32_t failed_frames_{0};
    std::string failing_stage_{};
    bool unhealthy_{false};

    mutable std::mutex zones_mutex_;
    ZoneMonitor zone_monitor_;
    FallSettings fall_settings_{};  // guarded by zones_mutex_

    FallFilter fall_filter_{};  // worker thread only

    NotificationClient notifier_;

    std::thread worker_;
    std::atomic<bool> stopped_{true};

    std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable consumed_cv_;
    std::atomic<bool> drop_old_frames_{true};
    cv::Mat pending_;
    bool has_pending_{false};
    bool reset_requested_{false};

    FrameCallback frame_callback_;
    StatsCallback stats_callback_;
    AlertCallback alert_callback_;
    HealthCallback health_callback_;
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_PIPELINE_H_
