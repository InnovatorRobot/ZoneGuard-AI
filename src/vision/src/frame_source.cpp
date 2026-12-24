#include "vision/frame_source.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

#include <QElapsedTimer>
#include <opencv2/videoio/registry.hpp>

namespace ZoneGuardAI
{
namespace Vision
{
namespace
{
bool isCameraIndex(QString const& source)
{
    bool isIndex{false};
    source.toInt(&isIndex);
    return isIndex;
}

// Sources that should keep running: cameras and network streams, not files.
bool looksLive(QString const& source)
{
    return isCameraIndex(source) || source.startsWith(QStringLiteral("/dev/")) ||
           (source.contains(QStringLiteral("://")) &&
            !source.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive));
}

bool sameImage(cv::Mat const& a, cv::Mat const& b)
{
    if (a.size() != b.size() || a.type() != b.type())
    {
        return false;
    }
    std::size_t const rowBytes{static_cast<std::size_t>(a.cols) * a.elemSize()};
    for (int row{0}; row < a.rows; ++row)
    {
        if (std::memcmp(a.ptr(row), b.ptr(row), rowBytes) != 0)
        {
            return false;  // live images differ in the first rows, so this is cheap
        }
    }
    return true;
}
}  // namespace

std::unique_ptr<cv::VideoCapture> FrameSource::openCapture(QString const& source)
{
    // A purely numeric source string is treated as a camera index; anything
    // else (file path or RTSP/HTTP URL) is opened as-is.
    if (isCameraIndex(source))
    {
        return std::make_unique<cv::VideoCapture>(source.toInt());
    }

    std::string const path{source.toStdString()};
    auto capture{std::make_unique<cv::VideoCapture>()};
#if CV_VERSION_MAJOR > 4 || (CV_VERSION_MAJOR == 4 && CV_VERSION_MINOR >= 6)
    // Without timeouts a dead stream can block for 30 s or more.
    auto const backends{cv::videoio_registry::getStreamBackends()};
    if (looksLive(source) &&
        std::find(backends.begin(), backends.end(), cv::CAP_FFMPEG) != backends.end())
    {
        capture->open(path,
                      cv::CAP_FFMPEG,
                      {cv::CAP_PROP_OPEN_TIMEOUT_MSEC, 5000, cv::CAP_PROP_READ_TIMEOUT_MSEC, 5000});
        if (capture->isOpened())
        {
            return capture;
        }
    }
#endif
    capture->open(path);
    return capture;
}

FrameSource::FrameSource(QObject* parent) : QObject(parent), opener_{&FrameSource::openCapture}
{}

FrameSource::~FrameSource()
{
    stop();
}

bool FrameSource::start(QString const& source)
{
    stop();

    source_ = source;
    cap_    = opener_(source);
    if (!cap_ || !cap_->isOpened())
    {
        cap_.reset();
        emit errorOccurred(QStringLiteral("Cannot open source: %1").arg(source));
        return false;
    }

    fps_        = cap_->get(cv::CAP_PROP_FPS);
    frame_size_ = cv::Size(static_cast<std::int32_t>(cap_->get(cv::CAP_PROP_FRAME_WIDTH)),
                           static_cast<std::int32_t>(cap_->get(cv::CAP_PROP_FRAME_HEIGHT)));

    // Seekable video files report a positive frame count; pace those to the
    // source FPS. Cameras and live streams are left unthrottled.
    double const frame_count{cap_->get(cv::CAP_PROP_FRAME_COUNT)};
    throttle_to_fps_ = !isCameraIndex(source) && (frame_count > 0.0) && (fps_ > 0.0);
    live_            = looksLive(source) && !throttle_to_fps_;

    running_.store(true);
    worker_ = std::thread(&FrameSource::run, this);
    return true;
}

void FrameSource::stop()
{
    {
        std::lock_guard<std::mutex> lock{wait_mutex_};
        running_.store(false);
    }
    wait_cv_.notify_all();
    if (worker_.joinable())
    {
        worker_.join();
    }
    cap_.reset();
}

bool FrameSource::waitWhileRunning(std::int64_t milliseconds)
{
    std::unique_lock<std::mutex> lock{wait_mutex_};
    wait_cv_.wait_for(lock, std::chrono::milliseconds(milliseconds), [this] {
        return !running_.load();
    });
    return running_.load();
}

bool FrameSource::reconnect(cv::Mat& frame)
{
    emit connectionLost();

    QElapsedTimer outage{};
    outage.start();
    bool reported{false};
    std::int64_t delay_ms{0};  // the first attempt is immediate

    while (running_.load())
    {
        std::int64_t const attempt_at{outage.elapsed() + delay_ms};
        while (outage.elapsed() < attempt_at)
        {
            std::int64_t wait_ms{attempt_at - outage.elapsed()};
            if (!reported)
            {
                // Wake up in time to report the outage, even during a long wait.
                wait_ms = std::min<std::int64_t>(
                    wait_ms,
                    std::max<std::int64_t>(1, policy_.offlineAfterMs - outage.elapsed()));
            }
            if (wait_ms > 0 && !waitWhileRunning(wait_ms))
            {
                return false;
            }
            if (!reported && outage.elapsed() >= policy_.offlineAfterMs)
            {
                reported = true;
                emit offline();
            }
        }

        cap_.reset();  // release a camera before opening it again
        cap_ = opener_(source_);
        // Only a decoded frame proves that the source works again.
        if (cap_ && cap_->isOpened() && cap_->read(frame) && !frame.empty())
        {
            emit reconnected(outage.elapsed());
            return true;
        }
        if (!reported && outage.elapsed() >= policy_.offlineAfterMs)
        {
            reported = true;
            emit offline();
        }
        delay_ms = (delay_ms == 0) ? policy_.firstDelayMs
                                   : std::min(delay_ms * 2, policy_.maxDelayMs);
    }
    return false;
}

void FrameSource::run()
{
    cv::Mat frame{};
    QElapsedTimer timer{};
    timer.start();
    std::int32_t num_frames{0};
    std::int64_t frame_index{0};
    QElapsedTimer capture_clock{};
    capture_clock.start();

    // Target wall-clock interval between frames for paced file playback.
    double const frame_interval_ms{throttle_to_fps_ ? (1000.0 / fps_) : 0.0};
    QElapsedTimer pace_timer{};
    pace_timer.start();

    // A stalled stream may keep returning the same picture.
    cv::Mat last_change{};
    QElapsedTimer unchanged_timer{};
    unchanged_timer.start();

    while (running_.load())
    {
        bool received{cap_ && cap_->read(frame) && !frame.empty()};
        if (received && live_)
        {
            if (!sameImage(frame, last_change))
            {
                frame.copyTo(last_change);
                unchanged_timer.restart();
            }
            else if (unchanged_timer.elapsed() >= policy_.frozenAfterMs)
            {
                received = false;
            }
        }

        if (!received)
        {
            if (!live_)
            {
                running_.store(false);
                emit sourceEnded();
                break;
            }
            if (!reconnect(frame))
            {
                break;
            }
            unchanged_timer.restart();
            timer.restart();
            num_frames = 0;
        }

        // A file plays at its own rate, however fast it is decoded.
        std::int64_t const timestamp_ms{
            throttle_to_fps_ ? std::llround(static_cast<double>(frame_index) * frame_interval_ms)
                             : capture_clock.elapsed()};
        ++frame_index;

        // Pace file playback to the source FPS so a video does not run at
        // decode speed. Sleep the remainder of this frame's time budget.
        if (throttle_to_fps_)
        {
            double const sleep_ms{frame_interval_ms -
                                  static_cast<double>(pace_timer.nsecsElapsed()) / 1.0e6};
            if (sleep_ms > 0.0)
            {
                std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(sleep_ms));
            }
            pace_timer.restart();
        }

        // Deep-copy: cv::VideoCapture reuses its internal buffer, so a clone
        // keeps the emitted frame valid for the consumer.
        emit frameReady(frame.clone(), timestamp_ms);

        // Report measured FPS roughly once per second.
        ++num_frames;
        std::int64_t const elapsed_ms{timer.elapsed()};
        if (elapsed_ms >= 1000)
        {
            emit fpsUpdated(static_cast<double>(num_frames) * 1000.0 /
                            static_cast<double>(elapsed_ms));
            num_frames = 0;
            timer.restart();
        }
    }
}

}  // namespace Vision
}  // namespace ZoneGuardAI
