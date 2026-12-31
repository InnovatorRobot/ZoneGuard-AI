#include "engine/message_writer.h"

#include <cstdint>
#include <utility>
#include <vector>

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

namespace ZoneGuardAI
{
namespace Engine
{
namespace
{
constexpr int kJpegQuality{82};

/** 32 bit, little endian. */
std::string lengthOf(std::string const& data)
{
    std::string length{};
    for (unsigned shift{0}; shift < 32; shift += 8)
    {
        length.push_back(static_cast<char>((data.size() >> shift) & 0xFFU));
    }
    return length;
}

std::string message(char kind, std::string const& content)
{
    return std::string(1, kind) + lengthOf(content) + content;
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

void MessageWriter::send(Json const& object)
{
    {
        std::lock_guard<std::mutex> const lock{mutex_};
        messages_.push_back(message('J', toText(object)));
    }
    cv_.notify_one();
}

void MessageWriter::sendFrame(cv::Mat const& frame, Json const& details)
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

std::string MessageWriter::encode(Frame const& frame)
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

    std::string const details{toText(frame.details)};
    std::string content{lengthOf(details) + details};
    content.append(reinterpret_cast<char const*>(jpeg.data()), jpeg.size());
    return message('F', content);
}

void MessageWriter::run()
{
    while (true)
    {
        std::string data{};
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
        if (!data.empty() && !sink_(data))
        {
            return;
        }
    }
}

}  // namespace Engine
}  // namespace ZoneGuardAI
