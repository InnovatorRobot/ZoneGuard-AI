#ifndef ZoneGuardAI_ENGINE_MESSAGE_WRITER_H_
#define ZoneGuardAI_ENGINE_MESSAGE_WRITER_H_

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

#include <QByteArray>
#include <QJsonObject>
#include <opencv2/opencv.hpp>

namespace ZoneGuardAI
{
namespace Engine
{
/**
 * Sends messages to the app that shows them, on its own thread, so a slow
 * reader can never hold up the detection. Messages are always delivered, in
 * order. Of the pictures only the newest one is kept.
 *
 * Each message is one byte for its kind, the length of the rest (32 bit, little
 * endian) and then:
 *   'J': a JSON object in UTF-8
 *   'F': the length of a JSON object (32 bit, little endian), that object and a
 *        picture as JPEG
 */
class MessageWriter
{
 public:
    /** Returns false once nobody reads any more. */
    using Sink = std::function<bool(QByteArray const&)>;

    explicit MessageWriter(Sink sink);

    /** Delivers the waiting messages first. */
    ~MessageWriter();

    MessageWriter(MessageWriter const&)            = delete;
    MessageWriter& operator=(MessageWriter const&) = delete;

    void send(QJsonObject const& message);

    /** `frame` must not be changed afterwards; large ones are made smaller. */
    void sendFrame(cv::Mat const& frame, QJsonObject const& details);

    /** Forget a picture that was not sent yet. */
    void dropFrame();

    static constexpr int kMaxFrameWidth{1280};

 private:
    struct Frame
    {
        cv::Mat image{};
        QJsonObject details{};
    };

    void run();
    static QByteArray encode(Frame const& frame);

    Sink sink_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<QByteArray> messages_{};
    std::optional<Frame> frame_{};
    bool stopping_{false};
    std::thread thread_;
};

}  // namespace Engine
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_ENGINE_MESSAGE_WRITER_H_
