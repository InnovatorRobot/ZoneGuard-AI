#include "core/pipeline.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <iostream>
#include <limits>
#include <utility>
#include <vector>

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
constexpr float kPoseDrawThreshold{0.05F};

// Minimum mean keypoint score for a tracker-predicted box to count as a
// measurement. Below this the pose model is most likely looking at background.
// Kept low on purpose: the detector often misses people for many seconds,
// above all once they are on the floor, and then only the pose keeps the track.
constexpr float kMinPredictedPoseScore{0.2F};

// Failed frames in a row before a model is reported as not working.
constexpr std::int32_t kMaxFailedFrames{5};

// Longest step between two frames that tracking sees. After a longer gap (e.g.
// a camera that reconnected) people have not been missing, only unseen, so
// their tracks must not expire because of it.
constexpr double kMaxFrameStepMs{1000.0};

// The frame rate is measured over periods of this length.
constexpr std::int64_t kFrameRatePeriodMs{3000};

// 14-node graph (13 kept COCO joints + appended neck at index 13).
std::array<std::pair<std::int32_t, std::int32_t>, 12> const kPoseEdges{{{0, 13},
                                                                        {1, 2},
                                                                        {1, 3},
                                                                        {3, 5},
                                                                        {2, 4},
                                                                        {4, 6},
                                                                        {13, 7},
                                                                        {13, 8},
                                                                        {7, 9},
                                                                        {8, 10},
                                                                        {9, 11},
                                                                        {10, 12}}};

std::array<cv::Scalar, 14> const kPointColors{{cv::Scalar(0, 255, 255),
                                               cv::Scalar(77, 255, 255),
                                               cv::Scalar(77, 255, 204),
                                               cv::Scalar(77, 204, 255),
                                               cv::Scalar(191, 255, 77),
                                               cv::Scalar(77, 191, 255),
                                               cv::Scalar(191, 255, 77),
                                               cv::Scalar(204, 77, 255),
                                               cv::Scalar(77, 255, 204),
                                               cv::Scalar(191, 77, 255),
                                               cv::Scalar(77, 255, 191),
                                               cv::Scalar(127, 77, 255),
                                               cv::Scalar(77, 255, 127),
                                               cv::Scalar(0, 255, 255)}};

std::array<cv::Scalar, 12> const kLineColors{{cv::Scalar(0, 215, 255),
                                              cv::Scalar(0, 255, 204),
                                              cv::Scalar(0, 134, 255),
                                              cv::Scalar(0, 255, 50),
                                              cv::Scalar(77, 255, 222),
                                              cv::Scalar(77, 196, 255),
                                              cv::Scalar(77, 135, 255),
                                              cv::Scalar(191, 255, 77),
                                              cv::Scalar(77, 255, 77),
                                              cv::Scalar(77, 222, 255),
                                              cv::Scalar(255, 156, 127),
                                              cv::Scalar(0, 127, 255)}};

void drawPose(cv::Mat& canvas, Pose const& pose)
{
    if (pose.keypoints.size() < kPointColors.size())
    {
        return;
    }

    std::array<bool, 14> visible{};
    std::array<cv::Point, 14> points{};

    for (std::size_t i{0}; i < kPointColors.size(); ++i)
    {
        PoseKeypoint const& keypoint{pose.keypoints[i]};
        if (keypoint.score <= kPoseDrawThreshold)
        {
            continue;
        }

        cv::Point const point{static_cast<std::int32_t>(keypoint.x),
                              static_cast<std::int32_t>(keypoint.y)};
        points[i]  = point;
        visible[i] = true;

        cv::circle(canvas, point, 3, kPointColors[i], -1, cv::LINE_AA);
    }

    for (std::size_t i{0}; i < kPoseEdges.size(); ++i)
    {
        auto const [startIndex, endIndex]{kPoseEdges[i]};
        if (!visible[startIndex] || !visible[endIndex])
        {
            continue;
        }

        cv::line(canvas, points[startIndex], points[endIndex], kLineColors[i], 2, cv::LINE_AA);
    }
}

// Bounding box that holds all valid keypoints, expanded by `expand` pixels.
// Ports main.kpt2bbox. Falls back to the detector box when no keypoint is valid.
TrackInput toTrackInput(Detection const& detection, Pose const& pose, float expand = 20.0F)
{
    TrackInput input{};
    input.keypoints = pose;
    input.predicted = detection.predicted;

    float minX{std::numeric_limits<float>::max()};
    float minY{std::numeric_limits<float>::max()};
    float maxX{std::numeric_limits<float>::lowest()};
    float maxY{std::numeric_limits<float>::lowest()};

    float scoreSum{0.0F};
    std::int32_t validCount{0};
    for (PoseKeypoint const& keypoint : pose.keypoints)
    {
        scoreSum += keypoint.score;
        if (keypoint.score <= kPoseDrawThreshold)
        {
            continue;
        }
        minX = std::min(minX, keypoint.x);
        minY = std::min(minY, keypoint.y);
        maxX = std::max(maxX, keypoint.x);
        maxY = std::max(maxY, keypoint.y);
        ++validCount;
    }

    if (validCount > 0)
    {
        input.x1 = minX - expand;
        input.y1 = minY - expand;
        input.x2 = maxX + expand;
        input.y2 = maxY + expand;
        input.confidence =
            scoreSum / static_cast<float>(std::max<std::size_t>(1U, pose.keypoints.size()));
    }
    else
    {
        input.x1         = detection.x1;
        input.y1         = detection.y1;
        input.x2         = detection.x2;
        input.y2         = detection.y2;
        input.confidence = detection.score;
    }

    return input;
}

// Greedy pose-box NMS: collapse overlapping pose-derived measurements (e.g. a
// real detection and the Kalman-predicted box for the same person) down to one
// measurement per person, keeping the highest-confidence box. This stands in
// for the reference pPose_nms.pose_nms and stops duplicate boxes from spawning
// duplicate tracks.
std::vector<TrackInput> nmsTrackInputs(std::vector<TrackInput> inputs, float iouThreshold)
{
    auto const iou = [](TrackInput const& a, TrackInput const& b) -> float {
        float const ix1{std::max(a.x1, b.x1)};
        float const iy1{std::max(a.y1, b.y1)};
        float const ix2{std::min(a.x2, b.x2)};
        float const iy2{std::min(a.y2, b.y2)};

        float const interW{std::max(0.0F, ix2 - ix1)};
        float const interH{std::max(0.0F, iy2 - iy1)};
        float const intersection{interW * interH};

        float const areaA{std::max(0.0F, a.x2 - a.x1) * std::max(0.0F, a.y2 - a.y1)};
        float const areaB{std::max(0.0F, b.x2 - b.x1) * std::max(0.0F, b.y2 - b.y1)};
        float const denominator{areaA + areaB - intersection};
        return (denominator <= 0.0F) ? 0.0F : intersection / denominator;
    };

    std::vector<std::size_t> order(inputs.size());
    for (std::size_t i{0}; i < order.size(); ++i)
    {
        order[i] = i;
    }
    std::sort(order.begin(), order.end(), [&inputs](std::size_t a, std::size_t b) {
        return inputs[a].confidence > inputs[b].confidence;
    });

    std::vector<TrackInput> kept{};
    kept.reserve(inputs.size());
    std::vector<char> suppressed(inputs.size(), 0);
    for (std::size_t oi{0}; oi < order.size(); ++oi)
    {
        std::size_t const idx{order[oi]};
        if (suppressed[idx] != 0)
        {
            continue;
        }
        kept.push_back(inputs[idx]);
        TrackInput& keptInput{kept.back()};
        for (std::size_t oj{oi + 1U}; oj < order.size(); ++oj)
        {
            std::size_t const jdx{order[oj]};
            if (suppressed[jdx] == 0 && iou(inputs[idx], inputs[jdx]) > iouThreshold)
            {
                suppressed[jdx] = 1;
                // A real detection backs this person even when the predicted
                // box scored higher and is the one we keep.
                keptInput.predicted = keptInput.predicted && inputs[jdx].predicted;
            }
        }
    }
    return kept;
}

// Draw a monitoring zone polygon (and its name) onto the frame.
void drawZone(cv::Mat& canvas,
              Zone const& zone,
              cv::Size frameSize,
              cv::Scalar const& color,
              std::int32_t thickness)
{
    std::vector<cv::Point> const points{zone.toPixelPolygon(frameSize)};
    if (points.size() < 2U)
    {
        return;
    }

    std::vector<std::vector<cv::Point>> const polygons{points};
    cv::polylines(canvas, polygons, /*isClosed=*/true, color, thickness, cv::LINE_AA);

    if (!zone.name.empty())
    {
        cv::putText(canvas,
                    zone.name,
                    points.front() + cv::Point(4, 16),
                    cv::FONT_HERSHEY_SIMPLEX,
                    0.5,
                    color,
                    1,
                    cv::LINE_AA);
    }
}
}  // namespace

cv::Scalar Pipeline::zoneColor(ZoneType type)
{
    switch (type)
    {
        case ZoneType::Rest:
            return {255, 128, 192};
        case ZoneType::Ignore:
            return {160, 160, 160};
        case ZoneType::Monitor:
            break;
    }
    return {255, 255, 0};
}

Pipeline::Pipeline()
{
    // No zones by default: ZoneMonitor then monitors the full frame, so falls
    // anywhere in view raise an alert until the user draws a zone.

    // Forward de-duplicated alerts to the registered UI callback, if any.
    notifier_.addSink([this](Alert const& alert) {
        AlertCallback callback;
        {
            std::lock_guard<std::mutex> lock{mutex_};
            callback = alert_callback_;
        }
        if (callback)
        {
            callback(alert);
        }
    });
}

Pipeline::~Pipeline()
{
    stop();
}

bool Pipeline::loadModels(std::string const& modelsDir)
{
    std::filesystem::path const detectorPath{std::filesystem::path{modelsDir} / "detector.onnx"};
    std::filesystem::path const posePath{std::filesystem::path{modelsDir} / "pose.onnx"};
    std::filesystem::path const actionPath{std::filesystem::path{modelsDir} / "action.onnx"};

    detector_loaded_ = detector_.load(detectorPath.string());
    pose_loaded_     = pose_estimator_.load(posePath.string());
    action_loaded_   = action_recognizer_.load(actionPath.string());

    missing_models_.clear();
    if (!detector_loaded_)
    {
        missing_models_.push_back(detectorPath.string());
    }
    if (!pose_loaded_)
    {
        missing_models_.push_back(posePath.string());
    }
    if (!action_loaded_)
    {
        missing_models_.push_back(actionPath.string());
    }
    return missing_models_.empty();
}

void Pipeline::start()
{
    if (!stopped_.load())
    {
        return;
    }
    stopped_.store(false);
    worker_ = std::thread(&Pipeline::run, this);
}

void Pipeline::stop()
{
    if (stopped_.exchange(true))
    {
        return;
    }
    cv_.notify_all();
    consumed_cv_.notify_all();
    if (worker_.joinable())
    {
        worker_.join();
    }
}

void Pipeline::reset()
{
    {
        std::lock_guard<std::mutex> lock{mutex_};
        pending_.release();
        has_pending_     = false;
        reset_requested_ = true;
    }
    consumed_cv_.notify_all();
}

void Pipeline::submit(cv::Mat const& bgrFrame, std::int64_t timestampMs)
{
    {
        std::unique_lock<std::mutex> lock{mutex_};
        if (!drop_old_frames_.load())
        {
            // Backpressure: block the caller (the capture thread) until the
            // worker has taken the previous frame, so no frame is dropped.
            // This keeps inter-frame motion small for stable tracking, matching
            // the reference CamLoader_Q which processes every video frame.
            consumed_cv_.wait(lock, [this] { return !has_pending_ || stopped_.load(); });
            if (stopped_.load())
            {
                return;
            }
        }
        pending_     = bgrFrame;  // latest wins (drop mode); always set in no-drop mode
        has_pending_ = true;
        pending_timestamp_ms_ = timestampMs;
    }
    cv_.notify_one();
}

void Pipeline::setDropOldFrames(bool drop)
{
    drop_old_frames_.store(drop);
    // Wake any capture thread currently blocked in submit() so a policy change
    // (or a switch back to drop mode) takes effect immediately.
    consumed_cv_.notify_all();
}

void Pipeline::setFrameCallback(FrameCallback callback)
{
    std::lock_guard<std::mutex> lock{mutex_};
    frame_callback_ = std::move(callback);
}

void Pipeline::setStatsCallback(StatsCallback callback)
{
    std::lock_guard<std::mutex> lock{mutex_};
    stats_callback_ = std::move(callback);
}

void Pipeline::setZones(std::vector<Zone> zones)
{
    std::lock_guard<std::mutex> lock{zones_mutex_};
    zone_monitor_.setZones(std::move(zones));
}

void Pipeline::setFallSettings(FallSettings const& settings)
{
    std::lock_guard<std::mutex> lock{zones_mutex_};
    fall_settings_ = settings;
}

std::vector<Zone> Pipeline::zones() const
{
    std::lock_guard<std::mutex> lock{zones_mutex_};
    return zone_monitor_.zones();
}

void Pipeline::setAlertCallback(AlertCallback callback)
{
    std::lock_guard<std::mutex> lock{mutex_};
    alert_callback_ = std::move(callback);
}

void Pipeline::setHealthCallback(HealthCallback callback)
{
    std::lock_guard<std::mutex> lock{mutex_};
    health_callback_ = std::move(callback);
}

void Pipeline::setLowFrameRateCallback(FrameRateCallback callback)
{
    std::lock_guard<std::mutex> lock{mutex_};
    low_frame_rate_callback_ = std::move(callback);
}

double Pipeline::elapsedSince(std::int64_t timestampMs)
{
    double const elapsedMs{has_last_frame_ ? static_cast<double>(timestampMs - last_frame_ms_)
                                           : ActionRecognizer::kPoseIntervalMs};
    has_last_frame_ = true;
    last_frame_ms_  = timestampMs;
    return std::clamp(elapsedMs, 1.0, kMaxFrameStepMs);
}

void Pipeline::updateFrameRate(std::int64_t timestampMs)
{
    std::int64_t const periodMs{timestampMs - rate_start_ms_};
    if (rate_frames_ == 0 || periodMs < 0)
    {
        rate_start_ms_ = timestampMs;
        rate_frames_   = 1;
        return;
    }
    if (periodMs < kFrameRatePeriodMs)
    {
        ++rate_frames_;
        return;
    }

    double const fps{rate_frames_ * 1000.0 / static_cast<double>(periodMs)};
    rate_start_ms_ = timestampMs;
    rate_frames_   = 1;

    // One slow period can be a short hiccup.
    slow_periods_ = (fps < kMinFrameRate) ? slow_periods_ + 1 : 0;
    if (slow_periods_ >= 2 && !low_frame_rate_)
    {
        low_frame_rate_ = true;
        reportFrameRate(fps);
    }
    else if (slow_periods_ == 0 && low_frame_rate_)
    {
        low_frame_rate_ = false;
        reportFrameRate(0.0);
    }
}

void Pipeline::reportFrameRate(double fps)
{
    FrameRateCallback callback;
    {
        std::lock_guard<std::mutex> lock{mutex_};
        callback = low_frame_rate_callback_;
    }
    if (callback)
    {
        callback(fps);
    }
}

void Pipeline::updateHealth(std::string const& failedStage,
                            std::vector<std::string> const& succeededStages)
{
    std::string message{};
    if (failedStage.empty())
    {
        // A stage that did not run (e.g. nobody in view) proves nothing, so a
        // reported failure stands until that same stage works again.
        if (std::find(succeededStages.begin(), succeededStages.end(), failing_stage_) ==
            succeededStages.end())
        {
            return;
        }
        failing_stage_.clear();
        failed_frames_ = 0;
        if (!unhealthy_)
        {
            return;
        }
        unhealthy_ = false;
    }
    else
    {
        if (!unhealthy_)
        {
            failing_stage_ = failedStage;
        }
        ++failed_frames_;
        if (unhealthy_ || failed_frames_ < kMaxFailedFrames)
        {
            return;
        }
        unhealthy_ = true;
        message    = "The " + failedStage + " model keeps failing";
    }

    HealthCallback callback;
    {
        std::lock_guard<std::mutex> lock{mutex_};
        callback = health_callback_;
    }
    if (callback)
    {
        callback(message);
    }
}

void Pipeline::addAlertSink(NotificationClient::Sink sink)
{
    notifier_.addSink(std::move(sink));
}

void Pipeline::setAlertCooldownMs(std::int64_t cooldownMs)
{
    notifier_.setCooldownMs(cooldownMs);
}

void Pipeline::run()
{
    while (!stopped_.load())
    {
        cv::Mat frame{};
        std::int64_t timestampMs{0};
        bool startClean{false};
        {
            std::unique_lock<std::mutex> lock{mutex_};
            cv_.wait(lock, [this] { return has_pending_ || stopped_.load(); });
            if (stopped_.load())
            {
                break;
            }
            frame        = pending_;
            timestampMs  = pending_timestamp_ms_;
            has_pending_ = false;
            startClean   = std::exchange(reset_requested_, false);
        }
        // Wake a capture thread blocked in submit() (no-drop/backpressure mode).
        consumed_cv_.notify_one();

        if (startClean)
        {
            tracker_     = makeTracker();
            fall_filter_ = FallFilter{};
            notifier_.reset();
            has_last_frame_ = false;
            rate_frames_    = 0;
            slow_periods_   = 0;
            if (std::exchange(low_frame_rate_, false))
            {
                reportFrameRate(0.0);
            }
        }

        if (frame.empty())
        {
            continue;
        }

        updateFrameRate(timestampMs);
        double const elapsedMs{elapsedSince(timestampMs)};

        std::int32_t numDetections{0};
        double inferenceMs{0.0};
        cv::Mat const annotated{process(frame, elapsedMs, numDetections, inferenceMs)};

        FrameCallback frameCallback;
        StatsCallback statsCallback;
        {
            std::lock_guard<std::mutex> lock{mutex_};
            frameCallback = frame_callback_;
            statsCallback = stats_callback_;
        }

        if (frameCallback)
        {
            frameCallback(annotated);
        }
        if (statsCallback)
        {
            statsCallback(numDetections, inferenceMs);
        }
    }
}

cv::Mat Pipeline::process(cv::Mat const& bgr,
                          double elapsedMs,
                          std::int32_t& numDetections,
                          double& inferenceMs)
{
    cv::Mat canvas{bgr};  // shared until we draw; clone only if we annotate

    numDetections = 0;
    inferenceMs   = 0.0;

    // Snapshot the zones and fall settings once so the worker evaluates them
    // lock-free.
    ZoneMonitor monitor{};
    FallSettings fallSettings{};
    {
        std::lock_guard<std::mutex> lock{zones_mutex_};
        monitor      = zone_monitor_;
        fallSettings = fall_settings_;
    }

    if (detector_loaded_)
    {
        auto const t0{std::chrono::steady_clock::now()};

        // Detect people on the full frame.
        Detections detections{detector_.detect(bgr)};
        std::string failedStage{};
        std::vector<std::string> succeededStages{};
        auto const recordStage = [&](char const* stage, bool failed) {
            if (!failed)
            {
                succeededStages.emplace_back(stage);
            }
            else if (failedStage.empty())
            {
                failedStage = stage;
            }
        };
        recordStage("detector", detector_.lastRunFailed());
        numDetections = static_cast<std::int32_t>(detections.size());
        auto const tDetect{std::chrono::steady_clock::now()};

        // Advance the Kalman trackers, then append every track's predicted box
        // to the detection list. This keeps each track's
        // pose window filling even on frames the detector missed (so the action
        // stops being stuck on "pending.."). Any duplicate boxes that overlap a
        // real detection are collapsed afterwards by pose-level NMS on the
        // trackInputs (the port's stand-in for the reference pose_nms), which
        // is what prevents duplicate boxes/tracks for one person.
        tracker_.predict(elapsedMs);
        for (Track const& track : tracker_.tracks())
        {
            cv::Vec4f const tlbr{track.toTlbr()};
            Detection predicted{};
            predicted.x1    = tlbr[0];
            predicted.y1    = tlbr[1];
            predicted.x2    = tlbr[2];
            predicted.y2    = tlbr[3];
            predicted.score = 0.5F;
            predicted.predicted = true;
            detections.push_back(predicted);
        }

        Poses poses{};
        if (pose_loaded_ && !detections.empty())
        {
            poses = pose_estimator_.estimate(bgr, detections);
            recordStage("pose", pose_estimator_.lastRunFailed());
        }
        auto const t1{std::chrono::steady_clock::now()};

        inferenceMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

        // Accumulated wall time spent inside the action ONNX model this frame
        // (one run per confirmed track with a full pose window). This is NOT
        // part of inferenceMs above, so it is reported separately below.
        double actionMs{0.0};

        canvas = bgr.clone();

        // Draw the monitoring zones underneath the detections/skeletons.
        for (Zone const& zone : monitor.zones())
        {
            if (zone.enabled)
            {
                drawZone(canvas, zone, bgr.size(), zoneColor(zone.type), 2);
            }
        }

        if (pose_loaded_)
        {
            // Build tracker measurements from the (real + predicted) poses, then
            // correct the trackers with this frame's observations.
            std::vector<TrackInput> trackInputs{};
            std::size_t const count{std::min(detections.size(), poses.size())};
            trackInputs.reserve(count);
            for (std::size_t i{0}; i < count; ++i)
            {
                // Without this check an empty scene would feed a track its own
                // prediction forever after the person has left.
                if (detections[i].predicted && poses[i].meanScore < kMinPredictedPoseScore)
                {
                    continue;
                }
                trackInputs.push_back(toTrackInput(detections[i], poses[i]));
            }

            // Collapse overlapping pose boxes (a real detection and the
            // predicted box for the same person, or a detector double-box) into
            // one measurement per person, mirroring the reference pose_nms.
            // Without this, duplicate measurements spawn duplicate tracks, the
            // tracks never survive long enough to buffer 30 poses, and the
            // action stays stuck on "pending..".
            trackInputs = nmsTrackInputs(std::move(trackInputs), 0.45F);

            tracker_.update(trackInputs);

            std::vector<std::int32_t> activeTrackIds{};
            for (Track const& track : tracker_.tracks())
            {
                activeTrackIds.push_back(track.id());
            }
            fall_filter_.keepOnly(activeTrackIds);

            for (Track const& track : tracker_.tracks())
            {
                if (!track.isConfirmed() || track.timeSinceUpdate() > 0)
                {
                    continue;
                }

                cv::Vec4f const box{track.toTlbr()};

                // Use the box center to place the person: a fallen body is
                // horizontal, so its bottom edge is a poor proxy.
                cv::Point2f const bodyPoint{(box[0] + box[2]) * 0.5F, (box[1] + box[3]) * 0.5F};
                ZoneMonitor::Coverage const coverage{monitor.coverageAt(bodyPoint, bgr.size())};
                std::vector<ZoneMonitor::Area> const& areas{coverage.areas};

                // Recognize the action once a full pose window is buffered.
                // per-track action label (default "pending..").
                std::string actionLabel{"pending.."};
                cv::Scalar actionColor{0, 255, 0};
                FallFilter::Status fall{};
                std::deque<Pose> const poseWindow{
                    track.poseWindow(action_recognizer_.timeSteps(),
                                     ActionRecognizer::kPoseIntervalMs)};
                if (action_loaded_ && !poseWindow.empty())
                {
                    auto const tActStart{std::chrono::steady_clock::now()};
                    ActionRecognizer::Result const action{
                        action_recognizer_.predict(poseWindow, bgr.size())};
                    actionMs += std::chrono::duration<double, std::milli>(
                                    std::chrono::steady_clock::now() - tActStart)
                                    .count();
                    if (action.failed || action.valid)
                    {
                        recordStage("action", action.failed);
                    }
                    if (action.valid)
                    {
                        actionLabel = cv::format("%s: %.2f%%",
                                                 action.name.c_str(),
                                                 action.confidence * 100.0F);
                        if (action.name == "Fall Down")
                        {
                            actionColor = cv::Scalar(255, 0, 0);
                        }
                        else if (action.name == "Lying Down")
                        {
                            actionColor = cv::Scalar(255, 200, 0);
                        }
                        // One prediction is too noisy to act on by itself.
                        fall = fall_filter_.update(track.id(),
                                                   action.name,
                                                   action.confidence,
                                                   track.clockMs(),
                                                   coverage.lyingIsNormal,
                                                   fallSettings);
                    }
                }

                // A confirmed fall or long lie inside a monitored area raises an alert.
                bool const isAlert{!areas.empty() && (fall.state == FallState::Fallen ||
                                                      fall.state == FallState::OnGround)};

                cv::Scalar const boxColor{isAlert ? cv::Scalar(0, 0, 255) : cv::Scalar(0, 255, 0)};
                cv::rectangle(
                    canvas,
                    cv::Point(static_cast<std::int32_t>(box[0]), static_cast<std::int32_t>(box[1])),
                    cv::Point(static_cast<std::int32_t>(box[2]), static_cast<std::int32_t>(box[3])),
                    boxColor,
                    2);

                if (isAlert)
                {
                    for (std::size_t const index : monitor.zonesAt(bodyPoint, bgr.size()))
                    {
                        drawZone(canvas,
                                 monitor.zones()[index],
                                 bgr.size(),
                                 cv::Scalar(0, 0, 255),
                                 3);
                    }

                    std::string areaNames{};
                    for (ZoneMonitor::Area const& area : areas)
                    {
                        areaNames += (areaNames.empty() ? "" : ", ") + area.name;
                    }
                    cv::putText(canvas,
                                cv::format("ALERT: %s", areaNames.c_str()),
                                cv::Point(static_cast<std::int32_t>(box[0]),
                                          static_cast<std::int32_t>(box[1]) - 8),
                                cv::FONT_HERSHEY_COMPLEX,
                                0.5,
                                cv::Scalar(0, 0, 255),
                                2);

                    // Raise a (debounced) notification for every zone the person is in.
                    Alert alert{};
                    alert.type = (fall.state == FallState::Fallen) ? AlertType::Fall
                                                                   : AlertType::PersonOnGround;
                    alert.trackId     = track.id();
                    alert.action      = fall.action;
                    alert.confidence  = fall.confidence;
                    alert.timestampMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                            std::chrono::system_clock::now().time_since_epoch())
                                            .count();
                    for (ZoneMonitor::Area const& area : areas)
                    {
                        alert.zoneId   = area.zoneId;
                        alert.zoneName = area.name;
                        notifier_.notify(alert);
                    }
                }

                cv::Point2f const trackCenter{track.center()};
                cv::putText(canvas,
                            cv::format("ID %d", track.id()),
                            cv::Point(static_cast<std::int32_t>(trackCenter.x),
                                      static_cast<std::int32_t>(trackCenter.y)),
                            cv::FONT_HERSHEY_COMPLEX,
                            0.5,
                            cv::Scalar(255, 0, 0),
                            2);

                cv::putText(canvas,
                            actionLabel,
                            cv::Point(static_cast<std::int32_t>(box[0]) + 5,
                                      static_cast<std::int32_t>(box[1]) + 15),
                            cv::FONT_HERSHEY_COMPLEX,
                            0.4,
                            actionColor,
                            1);

                if (Pose const* const pose{track.latestPose()}; pose != nullptr)
                {
                    drawPose(canvas, *pose);
                }
            }
        }
        else
        {
            for (Detection const& detection : detections)
            {
                cv::rectangle(canvas,
                              cv::Point(static_cast<std::int32_t>(detection.x1),
                                        static_cast<std::int32_t>(detection.y1)),
                              cv::Point(static_cast<std::int32_t>(detection.x2),
                                        static_cast<std::int32_t>(detection.y2)),
                              cv::Scalar(0, 255, 0),
                              2);
                cv::putText(canvas,
                            cv::format("person %.0f%%", detection.score * 100.0F),
                            cv::Point(static_cast<std::int32_t>(detection.x1) + 3,
                                      static_cast<std::int32_t>(detection.y1) - 5),
                            cv::FONT_HERSHEY_SIMPLEX,
                            0.5,
                            cv::Scalar(0, 255, 0),
                            1);
            }
        }

        updateHealth(failedStage, succeededStages);

        // TEMP instrumentation: real per-stage cost. detect+pose == inferenceMs;
        // action runs the 3rd ONNX model once per confirmed track and is extra.
        auto const tEnd{std::chrono::steady_clock::now()};
        double const detectMs{std::chrono::duration<double, std::milli>(tDetect - t0).count()};
        double const poseMs{std::chrono::duration<double, std::milli>(t1 - tDetect).count()};
        double const totalMs{std::chrono::duration<double, std::milli>(tEnd - t0).count()};
        std::cerr << "[perf] detect=" << detectMs << "ms pose=" << poseMs
                  << "ms action=" << actionMs
                  << "ms postproc=" << (totalMs - detectMs - poseMs - actionMs)
                  << "ms total=" << totalMs << "ms (n=" << numDetections << ")" << std::endl;
    }

    return canvas;
}

}  // namespace Core
}  // namespace ZoneGuardAI
