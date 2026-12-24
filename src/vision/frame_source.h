#ifndef ZoneGuardAI_VISION_FRAME_SOURCE_H_
#define ZoneGuardAI_VISION_FRAME_SOURCE_H_

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include <QObject>
#include <QString>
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
 * frames on a dedicated worker thread so the UI thread is never blocked. Each
 * decoded frame is delivered via the `frameReady` signal as a deep-copied BGR
 * cv::Mat, ready for the processing Pipeline.
 *
 * A camera or stream that fails or freezes is reopened until it works again or
 * stop() is called; a video file simply ends.
 *
 * This mirrors CameraLoader.py from the reference project, but uses Qt signals
 * instead of a Python queue/lock.
 */
class FrameSource : public QObject
{
    Q_OBJECT

 public:
    using Opener = std::function<std::unique_ptr<cv::VideoCapture>(QString const&)>;

    explicit FrameSource(QObject* parent = nullptr);
    ~FrameSource() override;

    /**
     * Open a camera index (as string, e.g. "0") or a file/URL path. Returns at
     * once: `started` or `errorOccurred` follows. Stops the previous source.
     */
    void start(QString const& source);

    /**
     * Stop without waiting for a slow camera: its thread closes the device in the
     * background. Nothing from the stopped source is delivered after this.
     */
    void stop();

    /** Replace the reconnect timing. Call before start(). */
    void setReconnectPolicy(ReconnectPolicy const& policy) { policy_ = policy; }

    /** Replace how sources are opened, e.g. in tests. Call before start(). */
    void setOpener(Opener opener) { opener_ = std::move(opener); }

 signals:
    /**
     * The source is open. Emitted on the capture thread before the first frame,
     * so receivers with a direct connection can prepare. `isFile` is true for a
     * video file and false for a camera or stream.
     */
    void opened(bool isFile);

    // `frameReady` is also emitted on the capture thread. All signals below are
    // emitted on this object's own thread and never for a stopped source.

    /** The source is open and frames follow. */
    void started();

    /**
     * Emitted for every successfully decoded frame (deep-copied BGR).
     * `timestampMs` only increases: the position in a video file, or the capture
     * time of a camera or stream.
     */
    void frameReady(cv::Mat const& frame, qint64 timestampMs);

    /** Measured throughput of the capture loop, in frames per second. */
    void fpsUpdated(double fps);

    /** Emitted when a video file ends. Cameras and streams reconnect instead. */
    void sourceEnded();

    /** A camera or stream stopped delivering; reconnecting has started. */
    void connectionLost();

    /** Emitted once per outage when it has lasted `offlineAfterMs`. */
    void offline();

    /** Frames are arriving again after an outage of the given length. */
    void reconnected(qint64 outageMs);

    /** Emitted on open/read errors with a human-readable message. */
    void errorOccurred(QString const& message);

 private slots:
    void deliverPosted();

 private:
    static std::unique_ptr<cv::VideoCapture> openCapture(QString const& source);

    /** One start(): owned by its capture thread, which may outlive stop(). */
    struct Session
    {
        QString source{};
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

    /** Runs `emitSignal` on this object's thread if the session is still current. */
    void post(SessionPtr const& session, std::function<void()> emitSignal);

    void joinThreads(bool finishedOnly);

    Opener opener_;
    ReconnectPolicy policy_{};

    SessionPtr session_{};
    std::vector<std::pair<SessionPtr, std::thread>> threads_{};

    // Signals waiting for this object's thread, with the session they belong to.
    std::mutex posted_mutex_;
    std::vector<std::pair<SessionPtr, std::function<void()>>> posted_{};

    // Held while a frame is delivered, so stop() cannot return in the middle.
    std::mutex delivery_mutex_;
};

}  // namespace Vision
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_VISION_FRAME_SOURCE_H_
