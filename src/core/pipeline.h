#ifndef ZoneGuardAI_CORE_PIPELINE_H_
#define ZoneGuardAI_CORE_PIPELINE_H_

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <opencv2/opencv.hpp>

#include "core/action_recognizer.h"
#include "core/detector.h"
#include "core/absence_filter.h"
#include "core/entry_filter.h"
#include "core/fall_filter.h"
#include "core/fall_rules.h"
#include "core/notification.h"
#include "core/pose_estimator.h"
#include "core/stay_filter.h"
#include "core/tracker.h"
#include "core/zone.h"

namespace ZoneGuardAI
{
namespace Core
{
/** A tracked person in one frame, for apps that draw the results themselves. */
struct Person
{
    std::int32_t trackId{-1};
    cv::Rect2f box{};  // relative to the frame, so 0 to 1 while fully in view
    bool alarm{false};  // fallen or long on the ground in a monitored area
};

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
    using FrameCallback =
        std::function<void(cv::Mat const&, std::vector<std::int32_t> const& alarmZoneIds)>;
    using ResultCallback = std::function<void(cv::Mat const&,
                                              std::vector<Person> const& people,
                                              std::vector<std::int32_t> const& alarmZoneIds)>;
    using StatsCallback = std::function<void(std::int32_t, double)>;
    using AlertCallback = std::function<void(Alert const&)>;
    using FrameRateCallback = std::function<void(double)>;
    using HealthCallback = std::function<void(std::string const&)>;

    Pipeline();
    ~Pipeline();

    Pipeline(Pipeline const&)            = delete;
    Pipeline& operator=(Pipeline const&) = delete;

    /**
     * Load models. `modelsDir` holds detector.onnx etc. Only before start().
     *
     * Returns whether monitoring can start. The action model is optional: without
     * it, `FallRules` recognise falls.
     */
    bool loadModels(std::string const& modelsDir);

    struct ModelProblem
    {
        std::string path{};
        std::string reason{};  // empty when the file is missing
    };

    /** The models that could not be used in the last loadModels(). */
    std::vector<ModelProblem> const& modelProblems() const { return model_problems_; }

    /** Whether a trained model recognises falls. It says how sure it is, rules do not. */
    bool usesActionModel() const { return action_loaded_; }

    void start();
    void stop();

    /**
     * Forget all tracks, fall states and past alerts, and drop a waiting frame.
     * Call when the video changes. Thread-safe; frames submitted afterwards are
     * processed with a clean state.
     */
    void reset();

    /**
     * Like `reset`, but it is the same camera after `outageMs` without pictures: the
     * time that people spend in a zone goes on.
     */
    void resetAfterOutage(std::int64_t outageMs);

    /**
     * Submit a BGR frame (deep-copied by the caller). Thread-safe; drops old.
     * `timestampMs` is when it was captured, from any steadily increasing clock.
     */
    void submit(cv::Mat const& bgrFrame, std::int64_t timestampMs);

    /**
     * Frame buffering policy. When `drop` is true (default) the pipeline keeps
     * only the latest frame and drops anything the worker cannot keep up with
     * (correct for live cameras). When false it applies backpressure so every
     * submitted frame is processed (no drop) - used for video files so the
     * tracker sees small inter-frame motion, matching the reference's
     * CamLoader_Q which processes every frame.
     */
    void setDropOldFrames(bool drop);

    /**
     * Invoked (on the worker thread) with every processed frame and the zones in
     * which somebody has fallen. Zones are not drawn on the frame.
     */
    void setFrameCallback(FrameCallback callback);

    /**
     * Invoked (on the worker thread) with every processed frame without any
     * drawing on it, and the people found. Without a frame callback nothing is
     * drawn at all. The frame may be kept: it is not written to afterwards.
     */
    void setResultCallback(ResultCallback callback);
    void setStatsCallback(StatsCallback callback);

    /**
     * Invoked (on the worker thread) when a model starts failing repeatedly,
     * with a description, and again with an empty string once it recovers.
     */
    void setHealthCallback(HealthCallback callback);

    /**
     * Invoked (on the worker thread) with the measured rate when too few frames
     * per second are analysed for reliable detection, and with 0 once enough are.
     */
    void setLowFrameRateCallback(FrameRateCallback callback);

    /** Below this many analysed frames per second falls may be missed. */
    static constexpr double kMinFrameRate{8.0};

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
    /** Time since the previous frame, limited to a plausible step. */
    double elapsedSince(std::int64_t timestampMs);
    void updateFrameRate(std::int64_t timestampMs);
    void reportFrameRate(double fps);
    cv::Mat process(cv::Mat const& bgr,
                    double elapsedMs,
                    bool draw,
                    std::int32_t& numDetections,
                    double& inferenceMs,
                    std::vector<Person>& people,
                    std::vector<std::int32_t>& alarmZoneIds);
    void updateHealth(std::string const& failedStage,
                      std::vector<std::string> const& succeededStages);

    Detector detector_;
    bool detector_loaded_{false};
    PoseEstimator pose_estimator_;
    bool pose_loaded_{false};
    ActionRecognizer action_recognizer_;
    Tracker makeTracker() const;
    Tracker tracker_{};
    bool action_loaded_{false};
    std::vector<ModelProblem> model_problems_{};

    // Worker-thread only: consecutive failed frames and the reported state.
    std::int32_t failed_frames_{0};
    std::string failing_stage_{};
    bool unhealthy_{false};

    // Worker-thread only: time of the previous frame and the measured rate.
    bool has_last_frame_{false};
    std::int64_t last_frame_ms_{0};
    std::int64_t rate_start_ms_{0};
    std::int32_t rate_frames_{0};
    std::int32_t slow_periods_{0};
    bool low_frame_rate_{false};

    // Set ZONEGUARD_SPEED to log the time per frame, see docs/speed.md.
    bool const log_speed_{std::getenv("ZONEGUARD_SPEED") != nullptr};

    mutable std::mutex zones_mutex_;
    ZoneMonitor zone_monitor_;
    FallSettings fall_settings_{};  // guarded by zones_mutex_

    AbsenceFilter absence_filter_{};  // worker thread only
    StayFilter stay_filter_{};    // worker thread only
    double clock_ms_{0.0};        // worker thread only: the time of the pictures
    FallRules fall_rules_{};      // worker thread only
    EntryFilter entry_filter_{};  // worker thread only
    FallFilter fall_filter_{};  // worker thread only

    NotificationClient notifier_;

    std::thread worker_;
    std::atomic<bool> stopped_{true};

    std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable consumed_cv_;
    std::atomic<bool> drop_old_frames_{true};
    cv::Mat pending_;
    std::int64_t pending_timestamp_ms_{0};
    bool has_pending_{false};
    bool reset_requested_{false};
    std::int64_t outage_ms_{-1};  // with a reset: -1 for another source

    FrameCallback frame_callback_;
    ResultCallback result_callback_;
    StatsCallback stats_callback_;
    AlertCallback alert_callback_;
    HealthCallback health_callback_;
    FrameRateCallback low_frame_rate_callback_;
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_PIPELINE_H_
