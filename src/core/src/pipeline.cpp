#include "core/pipeline.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <deque>
#include <filesystem>
#include <future>
#include <iostream>
#include <limits>
#include <thread>
#include <utility>
#include <vector>

#include "core/duplicates.h"
#include "core/manifest.h"

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
constexpr float kPoseDrawThreshold{0.05F};

std::int64_t wallClockMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// Minutes after midnight on the clock of this computer.
std::int32_t localMinuteOfDay()
{
    std::time_t const now{std::time(nullptr)};
    std::tm local{};
    localtime_r(&now, &local);
    return local.tm_hour * 60 + local.tm_min;
}

// Pixels between the outermost joints of a person and their box.
constexpr float kBoxMargin{20.0F};

// Failed frames in a row before a model is reported as not working.
constexpr std::int32_t kMaxFailedFrames{5};

// Longest step between two frames that tracking sees. After a longer gap (e.g.
// a camera that reconnected) people have not been missing, only unseen, so
// their tracks must not expire because of it.
constexpr double kMaxFrameStepMs{1000.0};

// The frame rate is measured over periods of this length.
constexpr std::int64_t kFrameRatePeriodMs{3000};

// OpenCV pictures are blue, green, red.
cv::Scalar const kGreen{0, 255, 0};
cv::Scalar const kRed{0, 0, 255};
cv::Scalar const kOrange{0, 200, 255};
cv::Scalar const kBlue{255, 0, 0};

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
TrackInput toTrackInput(Detection const& detection, Pose const& pose)
{
    float const expand{kBoxMargin};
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
}  // namespace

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

Tracker Pipeline::makeTracker() const
{
    TrackerSettings settings{};
    // Remembers as many poses as the action model needs.
    settings.historyMs = action_recognizer_.timeSteps() * ActionRecognizer::kPoseIntervalMs;
    return Tracker{settings};
}

Pipeline::~Pipeline()
{
    stop();
}

bool Pipeline::loadModels(std::string const& modelsDir)
{
    model_problems_.clear();
    auto const load = [&](auto& model, char const* file) {
        std::filesystem::path const path{std::filesystem::path{modelsDir} / file};
        std::error_code ignored{};
        std::string reason{};
        if (std::filesystem::exists(path, ignored))
        {
            try
            {
                model.load(path.string());
                return true;
            }
            catch (ModelError const& error)
            {
                reason = error.what();
            }
            catch (std::exception const& error)
            {
                std::cerr << "[Pipeline] '" << path.string() << "': " << error.what() << std::endl;
                reason = "The model could not be checked";
            }
        }
        model_problems_.push_back({path.string(), reason});
        return false;
    };
    detector_loaded_ = load(detector_, "detector.onnx");
    pose_loaded_     = load(pose_estimator_, "pose.onnx");
    std::error_code ignored{};
    action_loaded_ = std::filesystem::exists(std::filesystem::path{modelsDir} / "action.onnx",
                                             ignored) &&
                     load(action_recognizer_, "action.onnx");
    tracker_         = makeTracker();
    return model_problems_.empty();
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
    resetAfterOutage(-1);
}

void Pipeline::resetAfterOutage(std::int64_t outageMs)
{
    {
        std::lock_guard<std::mutex> lock{mutex_};
        pending_.release();
        has_pending_     = false;
        // Another source stays another source, even if its camera then fails too.
        bool const otherSource{outageMs < 0 || (reset_requested_ && outage_ms_ < 0)};
        outage_ms_       = otherSource ? -1 : outageMs;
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

void Pipeline::setResultCallback(ResultCallback callback)
{
    std::lock_guard<std::mutex> lock{mutex_};
    result_callback_ = std::move(callback);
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
        std::int64_t outageMs{-1};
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
            outageMs     = outage_ms_;
        }
        // Wake a capture thread blocked in submit() (no-drop/backpressure mode).
        consumed_cv_.notify_one();

        if (startClean)
        {
            tracker_     = makeTracker();
            fall_filter_ = FallFilter{};
            fall_rules_  = FallRules{};
            entry_filter_ = EntryFilter{};
            if (outageMs < 0)
            {
                stay_filter_    = StayFilter{};
                absence_filter_ = AbsenceFilter{};
            }
            else
            {
                stay_filter_.forgetTracks();
                clock_ms_ += static_cast<double>(outageMs);
            }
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
        std::vector<std::int32_t> alarmZoneIds{};
        std::vector<Person> people{};

        FrameCallback frameCallback;
        ResultCallback resultCallback;
        StatsCallback statsCallback;
        {
            std::lock_guard<std::mutex> lock{mutex_};
            frameCallback  = frame_callback_;
            resultCallback = result_callback_;
            statsCallback  = stats_callback_;
        }
        cv::Mat const annotated{process(frame,
                                        elapsedMs,
                                        static_cast<bool>(frameCallback),
                                        numDetections,
                                        inferenceMs,
                                        people,
                                        alarmZoneIds)};

        if (frameCallback)
        {
            frameCallback(annotated, alarmZoneIds);
        }
        if (resultCallback)
        {
            resultCallback(frame, people, alarmZoneIds);
        }
        if (statsCallback)
        {
            statsCallback(numDetections, inferenceMs);
        }
    }
}

cv::Mat Pipeline::process(cv::Mat const& bgr,
                          double elapsedMs,
                          bool draw,
                          std::int32_t& numDetections,
                          double& inferenceMs,
                          std::vector<Person>& people,
                          std::vector<std::int32_t>& alarmZoneIds)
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

        // Move the tracks on, then also look where a track expects a
        // person the detector missed. This keeps each track's pose window
        // filling (so the action stops being stuck on "pending..").
        tracker_.advance(elapsedMs);
        addPredictedPeople(detections, tracker_.tracks());

        Poses poses{};
        if (pose_loaded_ && !detections.empty())
        {
            poses = pose_estimator_.estimate(bgr, detections);
            recordStage("pose", pose_estimator_.lastRunFailed());
        }
        auto const t1{std::chrono::steady_clock::now()};

        inferenceMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

        // Time spent on the action model. Not part of inferenceMs above.
        double actionMs{0.0};

        if (draw)
        {
            canvas = bgr.clone();
        }

        if (pose_loaded_)
        {
            // Build tracker measurements from the (real + predicted) poses, then
            // continue the tracks with them.
            std::vector<TrackInput> trackInputs{};
            std::size_t const count{std::min(detections.size(), poses.size())};
            trackInputs.reserve(count);
            for (std::size_t i{0}; i < count; ++i)
            {
                // Without this check an empty scene would feed a track its own
                // prediction forever after the person has left.
                // The limit is low on purpose: the detector often misses people for many
                // seconds, above all on the floor, and only the pose keeps the track.
                if (detections[i].predicted &&
                    poses[i].meanScore < pose_estimator_.minPersonScore())
                {
                    continue;
                }
                trackInputs.push_back(toTrackInput(detections[i], poses[i]));
            }

            // Without this, duplicates start new tracks, no track lives long
            // enough to collect 30 poses and the action stays on "pending..".
            trackInputs = removeDuplicatePeople(trackInputs);

            tracker_.observe(trackInputs);

            std::vector<std::int32_t> activeTrackIds{};
            for (Track const& track : tracker_.tracks())
            {
                activeTrackIds.push_back(track.id());
            }
            fall_filter_.keepOnly(activeTrackIds);
            entry_filter_.keepOnly(activeTrackIds);

            std::vector<Track const*> visible{};
            for (Track const& track : tracker_.tracks())
            {
                if (track.isConfirmed() && track.isVisible())
                {
                    visible.push_back(&track);
                }
            }

            // Recognize the action of everyone whose pose window is full, all at
            // the same time: one after the other, five people take much longer.
            std::vector<ActionRecognizer::Result> actions(visible.size());
            clock_ms_ += elapsedMs;
            if (!action_loaded_)
            {
                std::vector<FallRules::Person> followed{};
                for (Track const* const track : visible)
                {
                    followed.push_back({track->id(), track->box(), track->latestPose()});
                }
                std::vector<ActionKind> const kinds{
                    fall_rules_.update(followed, clock_ms_, bgr.rows)};
                for (std::size_t i{0}; i < visible.size(); ++i)
                {
                    actions[i].kind       = kinds[i];
                    actions[i].name       = kinds[i] == ActionKind::Fall    ? "Falling"
                                            : kinds[i] == ActionKind::Lying ? "Lying"
                                                                            : "";
                    actions[i].confidence = 1.0F;
                    actions[i].valid      = true;
                }
            }
            else
            {
                auto const tActStart{std::chrono::steady_clock::now()};
                std::atomic<std::size_t> next{0U};
                auto const work = [&]() {
                    for (std::size_t i{next++}; i < visible.size(); i = next++)
                    {
                        std::deque<Pose> const poseWindow{visible[i]->poseWindow(
                            action_recognizer_.timeSteps(), ActionRecognizer::kPoseIntervalMs)};
                        if (!poseWindow.empty())
                        {
                            actions[i] = action_recognizer_.predict(poseWindow, bgr.size());
                        }
                    }
                };
                // This thread helps too, so one person needs no extra thread.
                std::size_t const workers{std::min<std::size_t>(
                    visible.size(), std::max(1U, std::thread::hardware_concurrency()))};
                std::vector<std::future<void>> helpers{};
                for (std::size_t i{1U}; i < workers; ++i)
                {
                    helpers.push_back(std::async(std::launch::async, work));
                }
                work();
                for (std::future<void>& helper : helpers)
                {
                    helper.get();
                }
                actionMs = std::chrono::duration<double, std::milli>(
                               std::chrono::steady_clock::now() - tActStart)
                               .count();
            }

            std::int32_t const minuteOfDay{localMinuteOfDay()};
            std::vector<cv::Point2f> feet{};
            std::vector<std::vector<ZoneMonitor::Area>> limited{};
            std::vector<StayFilter::Person> stays{};
            for (Track const* const track : visible)
            {
                cv::Vec4f const box{track->box()};
                // Somebody close to the camera has their feet below the picture.
                feet.emplace_back((box[0] + box[2]) * 0.5F,
                                  std::min(box[3] - kBoxMargin,
                                           static_cast<float>(bgr.rows) * 0.98F));
                limited.push_back(monitor.limitedAt(feet.back(), bgr.size()));
                stays.push_back({track->id(), {}});
                for (ZoneMonitor::Area const& area : limited.back())
                {
                    stays.back().zones.push_back({area.zoneId, area.maxStayMs});
                }
            }
            stay_filter_.update(stays, clock_ms_);

            // Nobody seen for too long. When a model fails nothing could be seen.
            if (failedStage.empty())
            {
                std::vector<AbsenceFilter::Watch> watches{};
                for (Zone const& zone : monitor.zones())
                {
                    if (!zone.enabled || zone.type != ZoneType::Absence)
                    {
                        continue;
                    }
                    // Half a person in the zone is enough: the feet or the middle.
                    bool isSomebodyThere{false};
                    for (std::size_t i{0}; i < visible.size(); ++i)
                    {
                        cv::Vec4f const box{visible[i]->box()};
                        for (cv::Point2f const& point :
                             {feet[i],
                              cv::Point2f{(box[0] + box[2]) * 0.5F, (box[1] + box[3]) * 0.5F}})
                        {
                            isSomebodyThere =
                                isSomebodyThere ||
                                zone.containsNormalized({point.x / static_cast<float>(bgr.cols),
                                                         point.y / static_cast<float>(bgr.rows)});
                        }
                    }
                    watches.push_back({zone.id,
                                       zone.maxAbsenceSeconds * 1000.0,
                                       zone.isActiveAt(minuteOfDay),
                                       isSomebodyThere});
                }
                absence_filter_.update(watches, elapsedMs);
                for (Zone const& zone : monitor.zones())
                {
                    if (absence_filter_.isOver(zone.id))
                    {
                        alarmZoneIds.push_back(zone.id);
                    }
                    if (absence_filter_.hasJustReached(zone.id))
                    {
                        Alert alert{};
                        alert.type        = AlertType::Absence;
                        alert.zoneId      = zone.id;
                        alert.zoneName    = zone.name;
                        alert.action      = "Nobody";
                        alert.timestampMs = wallClockMs();
                        notifier_.notify(alert);
                    }
                }
            }

            for (std::size_t i{0}; i < visible.size(); ++i)
            {
                Track const& track{*visible[i]};
                ActionRecognizer::Result const& action{actions[i]};
                cv::Vec4f const box{track.box()};

                // Use the box center to place the person: a fallen body is
                // horizontal, so its bottom edge is a poor proxy.
                cv::Point2f const bodyPoint{(box[0] + box[2]) * 0.5F, (box[1] + box[3]) * 0.5F};
                ZoneMonitor::Coverage const coverage{monitor.coverageAt(bodyPoint, bgr.size())};
                std::vector<ZoneMonitor::Area> const& areas{coverage.areas};

                // Per-track action label, until a full pose window is buffered.
                std::string actionLabel{action_loaded_ ? "pending.." : ""};
                cv::Scalar actionColor{kGreen};
                FallFilter::Status fall{};
                if (action_loaded_ && (action.failed || action.valid))
                {
                    recordStage("action", action.failed);
                }
                if (action.valid)
                {
                    actionLabel = action_loaded_ ? cv::format("%s: %.2f%%",
                                                              action.name.c_str(),
                                                              action.confidence * 100.0F)
                                                 : action.name;
                    if (action.kind == ActionKind::Fall)
                    {
                        actionColor = kRed;
                    }
                    else if (action.kind == ActionKind::Lying)
                    {
                        actionColor = kOrange;
                    }
                    // One prediction is too noisy to act on by itself.
                    fall = fall_filter_.update(track.id(),
                                               action.kind,
                                               action.name,
                                               action.confidence,
                                               track.ageMs(),
                                               coverage.lyingIsNormal,
                                               fallSettings);
                }

                // A confirmed fall or long lie inside a monitored area raises an alert.
                bool const isDown{!areas.empty() && (fall.state == FallState::Fallen ||
                                                     fall.state == FallState::OnGround)};

                // So does entering a no-entry zone, once per visit.
                std::vector<ZoneMonitor::Area> const forbidden{
                    monitor.forbiddenAt(feet[i], bgr.size(), minuteOfDay)};
                std::vector<std::int32_t> forbiddenIds{};
                for (ZoneMonitor::Area const& area : forbidden)
                {
                    forbiddenIds.push_back(area.zoneId);
                }
                std::vector<std::int32_t> const entered{
                    entry_filter_.update(track.id(), forbiddenIds, track.ageMs())};

                // The areas to show in red, each once.
                std::vector<ZoneMonitor::Area> alarmAreas{};
                auto const addAlarm = [&](ZoneMonitor::Area const& area) {
                    if (std::none_of(alarmAreas.begin(), alarmAreas.end(), [&](auto const& other) {
                            return other.zoneId == area.zoneId;
                        }))
                    {
                        alarmAreas.push_back(area);
                    }
                };
                for (ZoneMonitor::Area const& area : areas)
                {
                    if (isDown)
                    {
                        addAlarm(area);
                    }
                }
                for (ZoneMonitor::Area const& area : forbidden)
                {
                    if (entry_filter_.hasEntered(track.id(), area.zoneId))
                    {
                        addAlarm(area);
                    }
                }
                for (ZoneMonitor::Area const& area : limited[i])
                {
                    if (stay_filter_.isOver(track.id(), area.zoneId))
                    {
                        addAlarm(area);
                    }
                }
                bool const isAlert{!alarmAreas.empty()};

                float const frameWidth{static_cast<float>(bgr.cols)};
                float const frameHeight{static_cast<float>(bgr.rows)};
                people.push_back({track.id(),
                                  cv::Rect2f{box[0] / frameWidth,
                                             box[1] / frameHeight,
                                             (box[2] - box[0]) / frameWidth,
                                             (box[3] - box[1]) / frameHeight},
                                  isAlert});

                std::string areaNames{};
                for (ZoneMonitor::Area const& area : alarmAreas)
                {
                    areaNames += (areaNames.empty() ? "" : ", ") + area.name;
                    alarmZoneIds.push_back(area.zoneId);
                }

                Alert alert{};
                alert.trackId     = track.id();
                alert.timestampMs = wallClockMs();
                auto const notify = [&](ZoneMonitor::Area const& area) {
                    alert.zoneId   = area.zoneId;
                    alert.zoneName = area.name;
                    notifier_.notify(alert);
                };
                if (isDown)
                {
                    // Raise a (debounced) notification for every zone the person is in.
                    alert.type       = (fall.state == FallState::Fallen) ? AlertType::Fall
                                                                         : AlertType::PersonOnGround;
                    alert.action     = fall.action;
                    alert.confidence = action_loaded_ ? fall.confidence : 0.0F;
                    std::for_each(areas.begin(), areas.end(), notify);
                }
                alert.type       = AlertType::Entry;
                alert.action     = "Entered";
                alert.confidence = 0.0F;
                for (ZoneMonitor::Area const& area : forbidden)
                {
                    if (std::find(entered.begin(), entered.end(), area.zoneId) != entered.end())
                    {
                        notify(area);
                    }
                }

                alert.type   = AlertType::LongStay;
                alert.action = "Stayed";
                for (ZoneMonitor::Area const& area : limited[i])
                {
                    if (stay_filter_.hasJustReached(track.id(), area.zoneId))
                    {
                        notify(area);
                    }
                }

                if (!draw)
                {
                    continue;
                }

                cv::rectangle(
                    canvas,
                    cv::Point(static_cast<std::int32_t>(box[0]), static_cast<std::int32_t>(box[1])),
                    cv::Point(static_cast<std::int32_t>(box[2]), static_cast<std::int32_t>(box[3])),
                    isAlert ? kRed : kGreen,
                    2);
                if (isAlert)
                {
                    cv::putText(canvas,
                                cv::format("ALERT: %s", areaNames.c_str()),
                                cv::Point(static_cast<std::int32_t>(box[0]),
                                          static_cast<std::int32_t>(box[1]) - 8),
                                cv::FONT_HERSHEY_COMPLEX,
                                0.5,
                                kRed,
                                2);
                }

                cv::Point2f const trackCenter{(box[0] + box[2]) / 2.0F, (box[1] + box[3]) / 2.0F};
                cv::putText(canvas,
                            cv::format("ID %d", track.id()),
                            cv::Point(static_cast<std::int32_t>(trackCenter.x),
                                      static_cast<std::int32_t>(trackCenter.y)),
                            cv::FONT_HERSHEY_COMPLEX,
                            0.5,
                            kBlue,
                            2);

                cv::putText(canvas,
                            actionLabel,
                            cv::Point(static_cast<std::int32_t>(box[0]) + 5,
                                      static_cast<std::int32_t>(box[1]) + 15),
                            cv::FONT_HERSHEY_COMPLEX,
                            0.4,
                            actionColor,
                            1);

                drawPose(canvas, track.latestPose());
            }
        }
        else if (draw)
        {
            for (Detection const& detection : detections)
            {
                cv::rectangle(canvas,
                              cv::Point(static_cast<std::int32_t>(detection.x1),
                                        static_cast<std::int32_t>(detection.y1)),
                              cv::Point(static_cast<std::int32_t>(detection.x2),
                                        static_cast<std::int32_t>(detection.y2)),
                              kGreen,
                              2);
                cv::putText(canvas,
                            cv::format("person %.0f%%", detection.score * 100.0F),
                            cv::Point(static_cast<std::int32_t>(detection.x1) + 3,
                                      static_cast<std::int32_t>(detection.y1) - 5),
                            cv::FONT_HERSHEY_SIMPLEX,
                            0.5,
                            kGreen,
                            1);
            }
        }

        updateHealth(failedStage, succeededStages);

        if (log_speed_)
        {
            auto const tEnd{std::chrono::steady_clock::now()};
            auto const ms = [](auto from, auto to) {
                return std::chrono::duration<double, std::milli>(to - from).count();
            };
            std::cerr << "[speed] detector=" << ms(t0, tDetect) << " pose=" << ms(tDetect, t1)
                      << " action=" << actionMs << " other=" << ms(t1, tEnd) - actionMs
                      << " total=" << ms(t0, tEnd) << " people=" << people.size() << std::endl;
        }
    }

    return canvas;
}

}  // namespace Core
}  // namespace ZoneGuardAI
