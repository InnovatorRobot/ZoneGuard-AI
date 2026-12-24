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

    /** Open a camera index (as string, e.g. "0") or a file/URL path. */
    bool start(QString const& source);

    /** Stop the worker thread and release the capture device. */
    void stop();

    /** Replace the reconnect timing. Call before start(). */
    void setReconnectPolicy(ReconnectPolicy const& policy) { policy_ = policy; }

    /** Replace how sources are opened, e.g. in tests. Call before start(). */
    void setOpener(Opener opener) { opener_ = std::move(opener); }

    bool isRunning() const { return running_.load(); }

    double sourceFps() const { return fps_; }
    cv::Size frameSize() const { return frame_size_; }

    /**
     * True when the active source is a seekable video file (as opposed to a
     * live camera or stream). Valid after a successful start(). Callers use
     * this to choose a no-drop pipeline policy for files.
     */
    bool isSeekableFile() const { return throttle_to_fps_; }

 signals:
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

 private:
    static std::unique_ptr<cv::VideoCapture> openCapture(QString const& source);

    void run();

    /** Reopens the source; returns its first frame, or false when stopped. */
    bool reconnect(cv::Mat& frame);

    /** Sleeps, but returns early (false) when stop() is called. */
    bool waitWhileRunning(std::int64_t milliseconds);

    Opener opener_;
    ReconnectPolicy policy_{};
    QString source_{};
    std::unique_ptr<cv::VideoCapture> cap_;
    std::mutex wait_mutex_;
    std::condition_variable wait_cv_;
    std::thread worker_;
    std::atomic<bool> running_{false};

    double fps_ = 0.0;
    cv::Size frame_size_{0, 0};

    // True for seekable video files: the capture loop is paced to the source
    // FPS so playback runs at natural speed instead of as fast as it decodes.
    bool throttle_to_fps_{false};
    bool live_{false};
};

}  // namespace Vision
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_VISION_FRAME_SOURCE_H_
