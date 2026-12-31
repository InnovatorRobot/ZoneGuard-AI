#include "vision/frame_source.h"

#include "vision/source_address.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

#include <opencv2/videoio/registry.hpp>

namespace ZoneGuardAI
{
namespace Vision
{
namespace
{
/** The number of a camera, or -1 for anything else. */
int cameraIndex(std::string const& source)
{
    int index{-1};
    char const* const end{source.data() + source.size()};
    auto const [stop, error] = std::from_chars(source.data(), end, index);
    return error == std::errc{} && stop == end ? index : -1;
}

bool isAddress(std::string const& source)
{
    return source.find("://") != std::string::npos;
}

// Sources that should keep running: cameras and network streams, not files.
bool looksLive(std::string const& source)
{
    return cameraIndex(source) >= 0 || source.rfind("/dev/", 0) == 0 ||
           (isAddress(source) && !isFileAddress(source));
}

/** Measures the time since it was made or restarted. */
class Stopwatch
{
 public:
    std::int64_t elapsedMs() const
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_).count();
    }
    double elapsedMsExactly() const
    {
        return std::chrono::duration<double, std::milli>(Clock::now() - start_).count();
    }
    void restart() { start_ = Clock::now(); }

 private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point start_{Clock::now()};
};

/** Calls it if somebody has set it. */
template <typename Event, typename... Values>
void report(Event const& event, Values const&... values)
{
    if (event)
    {
        event(values...);
    }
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

std::unique_ptr<cv::VideoCapture> FrameSource::openCapture(std::string const& source)
{
    // A purely numeric source string is treated as a camera index; anything
    // else (file path or RTSP/HTTP URL) is opened as-is.
    if (int const index{cameraIndex(source)}; index >= 0)
    {
        return std::make_unique<cv::VideoCapture>(index);
    }

    auto capture{std::make_unique<cv::VideoCapture>()};
    if (!looksLive(source) || !isAddress(source))
    {
        capture->open(source);
        return capture;
    }

    // Try only the network backends: others cannot help, and they print the
    // whole address, including the password, to the console.
    auto const backends{cv::videoio_registry::getStreamBackends()};
    for (cv::VideoCaptureAPIs const backend : {cv::CAP_FFMPEG, cv::CAP_GSTREAMER})
    {
        if (std::find(backends.begin(), backends.end(), backend) == backends.end())
        {
            continue;
        }
#if CV_VERSION_MAJOR > 4 || (CV_VERSION_MAJOR == 4 && CV_VERSION_MINOR >= 6)
        if (backend == cv::CAP_FFMPEG)
        {
            // Without timeouts a dead stream can block for 30 s or more.
            capture->open(
                source,
                backend,
                {cv::CAP_PROP_OPEN_TIMEOUT_MSEC, 5000, cv::CAP_PROP_READ_TIMEOUT_MSEC, 5000});
        }
        else
#endif
        {
            capture->open(source, backend);
        }
        if (capture->isOpened())
        {
            break;
        }
    }
    return capture;
}

FrameSource::FrameSource(Poster poster) :
    poster_{std::move(poster)}, opener_{&FrameSource::openCapture}
{}

FrameSource::~FrameSource()
{
    stop();
    joinThreads(false);
}

void FrameSource::start(std::string const& source)
{
    stop();

    auto session{std::make_shared<Session>()};
    session->source = source;
    session->opener = opener_;
    session->policy = policy_;
    for (auto const& [earlier, thread] : threads_)
    {
        if (earlier->source == source)
        {
            session->previous.push_back(earlier);
        }
    }

    session_ = session;
    threads_.emplace_back(session, std::thread([this, session] { run(session); }));
}

void FrameSource::stop()
{
    if (session_)
    {
        {
            std::scoped_lock const lock{delivery_mutex_, session_->waitMutex};
            session_->running.store(false);
        }
        session_->waitCv.notify_all();
        session_.reset();
    }
    joinThreads(true);
}

void FrameSource::joinThreads(bool finishedOnly)
{
    for (auto it = threads_.begin(); it != threads_.end();)
    {
        if (finishedOnly && !it->first->finished.load())
        {
            ++it;
            continue;
        }
        it->second.join();
        it = threads_.erase(it);
    }
}

void FrameSource::post(SessionPtr const& session, std::function<void()> report)
{
    {
        std::lock_guard<std::mutex> lock{posted_mutex_};
        posted_.emplace_back(session, std::move(report));
    }
    poster_([this, alive = std::weak_ptr<bool>{alive_}] {
        if (!alive.expired())
        {
            deliverPosted();
        }
    });
}

void FrameSource::deliverPosted()
{
    std::vector<std::pair<SessionPtr, std::function<void()>>> posted{};
    {
        std::lock_guard<std::mutex> lock{posted_mutex_};
        posted.swap(posted_);
    }
    for (auto const& [session, reportNow] : posted)
    {
        // Checked each time: a receiver may stop or replace the source.
        if (session == session_)
        {
            reportNow();
        }
    }
}

bool FrameSource::waitWhileRunning(Session& session, std::int64_t milliseconds)
{
    std::unique_lock<std::mutex> lock{session.waitMutex};
    session.waitCv.wait_for(lock, std::chrono::milliseconds(milliseconds), [&session] {
        return !session.running.load();
    });
    return session.running.load();
}

void FrameSource::run(SessionPtr const& session)
{
    if (open(session))
    {
        capture(session);
    }
    session->capture.reset();
    session->previous.clear();
    session->finished.store(true);
}

bool FrameSource::open(SessionPtr const& session)
{
    // A camera can only be opened once, so let an earlier session release it.
    for (SessionPtr const& earlier : session->previous)
    {
        while (!earlier->finished.load())
        {
            if (!waitWhileRunning(*session, 10))
            {
                return false;
            }
        }
    }

    session->capture = session->opener(session->source);
    if (!session->capture || !session->capture->isOpened())
    {
        std::string const message{"Cannot open source: " + hideSecrets(session->source)};
        post(session, [this, message] { report(events_.errorOccurred, message); });
        return false;
    }

    // Video files report a positive frame count; pace those to the source FPS.
    // Cameras and live streams are left unthrottled.
    double const fps{session->capture->get(cv::CAP_PROP_FPS)};
    double const frame_count{session->capture->get(cv::CAP_PROP_FRAME_COUNT)};
    bool const is_file{cameraIndex(session->source) < 0 && frame_count > 0.0 && fps > 0.0};
    session->frameIntervalMs = is_file ? 1000.0 / fps : 0.0;
    session->live            = looksLive(session->source) && !is_file;

    {
        std::lock_guard<std::mutex> lock{delivery_mutex_};
        if (!session->running.load())
        {
            return false;
        }
        report(events_.opened, is_file);
    }
    post(session, [this] { report(events_.started); });
    return true;
}

bool FrameSource::reconnect(SessionPtr const& session, cv::Mat& frame)
{
    ReconnectPolicy const& policy{session->policy};
    post(session, [this] { report(events_.connectionLost); });

    Stopwatch const outage{};
    bool reported{false};
    std::int64_t delay_ms{0};  // the first attempt is immediate

    while (session->running.load())
    {
        std::int64_t const attempt_at{outage.elapsedMs() + delay_ms};
        while (outage.elapsedMs() < attempt_at)
        {
            std::int64_t wait_ms{attempt_at - outage.elapsedMs()};
            if (!reported)
            {
                // Wake up in time to report the outage, even during a long wait.
                wait_ms = std::min<std::int64_t>(
                    wait_ms,
                    std::max<std::int64_t>(1, policy.offlineAfterMs - outage.elapsedMs()));
            }
            if (wait_ms > 0 && !waitWhileRunning(*session, wait_ms))
            {
                return false;
            }
            if (!reported && outage.elapsedMs() >= policy.offlineAfterMs)
            {
                reported = true;
                post(session, [this] { report(events_.offline); });
            }
        }

        session->capture.reset();  // release a camera before opening it again
        session->capture = session->opener(session->source);
        // Only a decoded frame proves that the source works again.
        if (session->capture && session->capture->isOpened() && session->capture->read(frame) &&
            !frame.empty())
        {
            std::int64_t const outage_ms{outage.elapsedMs()};
            post(session, [this, outage_ms] { report(events_.reconnected, outage_ms); });
            return true;
        }
        if (!reported && outage.elapsedMs() >= policy.offlineAfterMs)
        {
            reported = true;
            post(session, [this] { report(events_.offline); });
        }
        delay_ms = (delay_ms == 0) ? policy.firstDelayMs
                                   : std::min(delay_ms * 2, policy.maxDelayMs);
    }
    return false;
}

void FrameSource::capture(SessionPtr const& session)
{
    cv::Mat frame{};
    std::int64_t frame_index{0};
    Stopwatch const capture_clock{};

    // Target wall-clock interval between frames for paced file playback.
    double const frame_interval_ms{session->frameIntervalMs};
    bool const is_file{frame_interval_ms > 0.0};
    Stopwatch pace_timer{};

    // A stalled stream may keep returning the same picture.
    cv::Mat last_change{};
    Stopwatch unchanged_timer{};

    while (session->running.load())
    {
        bool received{session->capture && session->capture->read(frame) && !frame.empty()};
        if (received && session->live)
        {
            if (!sameImage(frame, last_change))
            {
                frame.copyTo(last_change);
                unchanged_timer.restart();
            }
            else if (unchanged_timer.elapsedMs() >= session->policy.frozenAfterMs)
            {
                received = false;
            }
        }

        if (!received)
        {
            if (!session->live)
            {
                post(session, [this] { report(events_.sourceEnded); });
                break;
            }
            if (!reconnect(session, frame))
            {
                break;
            }
            unchanged_timer.restart();
        }

        // A file plays at its own rate, however fast it is decoded.
        std::int64_t const timestamp_ms{
            is_file ? std::llround(static_cast<double>(frame_index) * frame_interval_ms)
                    : capture_clock.elapsedMs()};
        ++frame_index;

        // Pace file playback to the source FPS so a video does not run at
        // decode speed. Sleep the remainder of this frame's time budget.
        if (is_file)
        {
            double const sleep_ms{frame_interval_ms - pace_timer.elapsedMsExactly()};
            if (sleep_ms > 0.0)
            {
                std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(sleep_ms));
            }
            pace_timer.restart();
        }

        // Deep-copy: cv::VideoCapture reuses its internal buffer, so a clone
        // keeps the emitted frame valid for the consumer.
        {
            std::lock_guard<std::mutex> lock{delivery_mutex_};
            if (!session->running.load())
            {
                break;
            }
            report(events_.frameReady, frame.clone(), timestamp_ms);
        }
    }
}

}  // namespace Vision
}  // namespace ZoneGuardAI
