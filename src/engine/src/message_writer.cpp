#include "engine/message_writer.h"

#include <cstdint>
#include <utility>
#include <vector>

#include <QJsonDocument>
#include <QtEndian>

namespace ZoneGuardAI
{
namespace Engine
{
namespace
{
constexpr int kJpegQuality{82};

QByteArray lengthOf(QByteArray const& data)
{
    QByteArray length(4, '\0');
    qToLittleEndian(static_cast<quint32>(data.size()), length.data());
    return length;
}

QByteArray toBytes(QJsonObject const& object)
{
    return QJsonDocument{object}.toJson(QJsonDocument::Compact);
}

QByteArray message(char kind, QByteArray const& content)
{
    return QByteArray(1, kind) + lengthOf(content) + content;
}
}  // namespace

MessageWriter::MessageWriter(Sink sink) :
    sink_{std::move(sink)}, thread_{[this] { run(); }}
{}

MessageWriter::~MessageWriter()
{
    {
        std::lock_guard<std::mutex> const lock{mutex_};
        stopping_ = true;
    }
    cv_.notify_one();
    thread_.join();
}

void MessageWriter::send(QJsonObject const& object)
{
    {
        std::lock_guard<std::mutex> const lock{mutex_};
        messages_.push_back(message('J', toBytes(object)));
    }
    cv_.notify_one();
}

void MessageWriter::sendFrame(cv::Mat const& frame, QJsonObject const& details)
{
    {
        std::lock_guard<std::mutex> const lock{mutex_};
        frame_ = Frame{frame, details};
    }
    cv_.notify_one();
}

void MessageWriter::dropFrame()
{
    std::lock_guard<std::mutex> const lock{mutex_};
    frame_.reset();
}

QByteArray MessageWriter::encode(Frame const& frame)
{
    cv::Mat image{frame.image};
    if (image.cols > kMaxFrameWidth)
    {
        double const scale{static_cast<double>(kMaxFrameWidth) / image.cols};
        cv::Mat smaller{};
        cv::resize(image, smaller, {}, scale, scale, cv::INTER_AREA);
        image = smaller;
    }
    std::vector<unsigned char> jpeg{};
    if (!cv::imencode(".jpg", image, jpeg, {cv::IMWRITE_JPEG_QUALITY, kJpegQuality}))
    {
        return {};
    }

    QByteArray const details{toBytes(frame.details)};
    QByteArray content{lengthOf(details) + details};
    content.append(reinterpret_cast<char const*>(jpeg.data()), static_cast<int>(jpeg.size()));
    return message('F', content);
}

void MessageWriter::run()
{
    while (true)
    {
        QByteArray data{};
        std::optional<Frame> frame{};
        {
            std::unique_lock<std::mutex> lock{mutex_};
            cv_.wait(lock, [this] { return stopping_ || frame_ || !messages_.empty(); });
            if (!messages_.empty())
            {
                data = std::move(messages_.front());
                messages_.pop_front();
            }
            else if (stopping_)
            {
                return;
            }
            else
            {
                std::swap(frame, frame_);
            }
        }
        if (frame)
        {
            data = encode(*frame);
        }
        if (!data.isEmpty() && !sink_(data))
        {
            return;
        }
    }
}

}  // namespace Engine
}  // namespace ZoneGuardAI
