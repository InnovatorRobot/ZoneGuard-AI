#ifndef ZoneGuardAI_VISION_FRAME_SOURCE_H_
#define ZoneGuardAI_VISION_FRAME_SOURCE_H_

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <opencv2/opencv.hpp>

namespace ZoneGuardAI
{
namespace Vision
{
/** Timing of the recovery from a lost camera or stream. */
struct ReconnectPolicy
{
    std::int64_t firstDelayMs{1000};    // doubles after each failed attempt
    std::int64_t maxDelayMs{30000};     // longest wait between attempts
    std::int64_t offlineAfterMs{30000};  // outage length that raises `offline`
    std::int64_t frozenAfterMs{30000};  // identical pictures count as a lost stream
};

/**
 * Threaded video capture source.
 *
 * Wraps cv::VideoCapture (camera index, video file, or RTSP/HTTP URL) and grabs
 * frames on a dedicated worker thread so the owner is never blocked. Each
 * decoded frame is delivered to `Events::frameReady` as a deep-copied BGR
 * cv::Mat, ready for the processing Pipeline.
 *
 * A camera or stream that fails or freezes is reopened until it works again or
 * stop() is called; a video file simply ends.
 */
class FrameSource
{
 public:
    using Opener = std::function<std::unique_ptr<cv::VideoCapture>(std::string const&)>;

    /** Runs a task later on the thread that uses this object. */
    using Poster = std::function<void(std::function<void()>)>;

    /** What it reports. Set all that are needed before start(). */
    struct Events
    {
        // These two are called on the capture thread.

        /**
         * The source is open and its first frame follows. `isFile` is true for a
         * video file and false for a camera or stream.
         */
        std::function<void(bool isFile)> opened{};

        /**
         * Called for every successfully decoded frame (deep-copied BGR).
         * `timestampMs` only increases: the position in a video file, or the capture
         * time of a camera or stream.
         */
        std::function<void(cv::Mat const& frame, std::int64_t timestampMs)> frameReady{};

        // All below run through the poster and never for a stopped source.

        /** The source is open and frames follow. */
        std::function<void()> started{};

        /** A video file has ended. Cameras and streams reconnect instead. */
        std::function<void()> sourceEnded{};

        /** A camera or stream stopped delivering; reconnecting has started. */
        std::function<void()> connectionLost{};

        /** Once per outage, when it has lasted `offlineAfterMs`. */
        std::function<void()> offline{};

        /** Frames are arriving again after an outage of the given length. */
        std::function<void(std::int64_t outageMs)> reconnected{};

        /** The source cannot be opened, with a text for people. */
        std::function<void(std::string const& message)> errorOccurred{};
    };

    explicit FrameSource(Poster poster);
    ~FrameSource();

    FrameSource(FrameSource const&)            = delete;
    FrameSource& operator=(FrameSource const&) = delete;

    /** Call before start(). */
    void setEvents(Events events) { events_ = std::move(events); }
    Events const& events() const { return events_; }

    /**
     * Open a camera index (as string, e.g. "0") or a file/URL path. Returns at
     * once: `started` or `errorOccurred` follows. Stops the previous source.
     */
    void start(std::string const& source);

    /**
     * Stop without waiting for a slow camera: its thread closes the device in the
     * background. Nothing from the stopped source is delivered after this.
     */
    void stop();

    /** Replace the reconnect timing. Call before start(). */
    void setReconnectPolicy(ReconnectPolicy const& policy) { policy_ = policy; }

    /** Replace how sources are opened, e.g. in tests. Call before start(). */
    void setOpener(Opener opener) { opener_ = std::move(opener); }

 private:
    static std::unique_ptr<cv::VideoCapture> openCapture(std::string const& source);

    /** One start(): owned by its capture thread, which may outlive stop(). */
    struct Session
    {
        std::string source{};
        Opener opener{};
        ReconnectPolicy policy{};
        // Earlier sessions that may still hold the same camera.
        std::vector<std::shared_ptr<Session>> previous{};

        std::atomic<bool> running{true};
        std::atomic<bool> finished{false};
        std::mutex waitMutex{};
        std::condition_variable waitCv{};

        // Capture thread only.
        std::unique_ptr<cv::VideoCapture> capture{};
        double frameIntervalMs{0.0};  // > 0 for video files: play at natural speed
        bool live{false};
    };
    using SessionPtr = std::shared_ptr<Session>;

    void run(SessionPtr const& session);
    bool open(SessionPtr const& session);
    void capture(SessionPtr const& session);

    /** Reopens the source; returns its first frame, or false when stopped. */
    bool reconnect(SessionPtr const& session, cv::Mat& frame);

    /** Sleeps, but returns early (false) when the session is stopped. */
    static bool waitWhileRunning(Session& session, std::int64_t milliseconds);

    /** Runs `report` on the owner's thread if the session is still current. */
    void post(SessionPtr const& session, std::function<void()> report);
    void deliverPosted();

    void joinThreads(bool finishedOnly);

    Poster poster_;
    Events events_{};
    Opener opener_;
    ReconnectPolicy policy_{};

    SessionPtr session_{};
    std::vector<std::pair<SessionPtr, std::thread>> threads_{};

    // Reports waiting for the owner's thread, with the session they belong to.
    std::mutex posted_mutex_;
    std::vector<std::pair<SessionPtr, std::function<void()>>> posted_{};

    // Held while a frame is delivered, so stop() cannot return in the middle.
    std::mutex delivery_mutex_;

    // Gone with this object, so a task that still waits then does nothing.
    std::shared_ptr<bool> const alive_{std::make_shared<bool>(true)};
};

}  // namespace Vision
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_VISION_FRAME_SOURCE_H_
