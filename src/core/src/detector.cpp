#include "core/detector.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <utility>

#include "core/boxes.h"
#include "core/planes.h"
#include "core/session.h"

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
// Side lengths, in pixels of the input, of the grid cells the model looks at.
constexpr std::array<std::int32_t, 3> kCellSizes{8, 16, 32};

// Each cell reports x, y, width, height, certainty, then one score per class.
constexpr std::int64_t kBoxValues{5};

// The grey the model was trained with around the picture.
constexpr double kPadding{114.0};

std::int64_t cellCount(std::int64_t inputSize)
{
    std::int64_t count{0};
    for (std::int32_t const cell : kCellSizes)
    {
        count += (inputSize / cell) * (inputSize / cell);
    }
    return count;
}

// Keeps the best box of each group of overlapping boxes. Boxes are not averaged:
// the average of two people fits neither.
Detections nonMaxSuppression(Detections candidates, float nmsThreshold)
{
    std::sort(candidates.begin(), candidates.end(), [](Detection const& lhs, Detection const& rhs) {
        return lhs.score > rhs.score;
    });

    Detections kept{};
    for (Detection const& candidate : candidates)
    {
        if (std::none_of(kept.begin(), kept.end(), [&](Detection const& better) {
                return boxOverlap(better, candidate) > nmsThreshold;
            }))
        {
            kept.push_back(candidate);
        }
    }
    return kept;
}

// Most people are upright, so that side comes twice.
constexpr std::array<Side, 4> kRound{
    Side::Upright, Side::Clockwise, Side::Upright, Side::Counterclockwise};

// While somebody is found from one side, every fourth picture is searched from another.
constexpr std::size_t kOtherSideEvery{4U};
}  // namespace

Detector::Detector() : env_(ORT_LOGGING_LEVEL_WARNING, "zoneguard-detector")
{
    // 0 lets ONNX Runtime use all available CPU cores for intra-op parallelism.
    session_options_.SetIntraOpNumThreads(0);
    // The detector and the pose model each have their own threads. By default idle threads
    // keep checking for work, which slows down the other model, so let them sleep.
    session_options_.AddConfigEntry("session.intra_op.allow_spinning", "0");
    session_options_.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
}

Detector::~Detector() = default;

void Detector::load(std::string const& onnxPath)
{
    session_.reset();
    Manifest const manifest{onnxPath};
    auto session = openModel(env_, onnxPath, session_options_, manifest);

    Manifest::Shape const input{manifest.inputShape(0)};
    std::int32_t const largestCell{kCellSizes.back()};
    if (!sameShape(input, {1, 3, -1, -1}) || input[2] < largestCell || input[2] != input[3] ||
        input[2] % largestCell != 0)
    {
        manifest.fail("must describe one square picture as input, not " + describe(input));
    }
    std::int32_t const personClass{manifest.integer("postprocessing.person_class", 0, 10000)};
    Manifest::Shape const output{manifest.outputShape(0)};
    if (!sameShape(output, {1, cellCount(input[2]), -1}) || output[2] <= kBoxValues + personClass)
    {
        manifest.fail("must describe the boxes of a YOLOX model as output, not " +
                      describe(output));
    }
    conf_threshold_ = static_cast<float>(manifest.number("postprocessing.conf_thres", 0.0, 1.0));
    sure_threshold_ = static_cast<float>(manifest.number("postprocessing.sure_thres", 0.0, 1.0));
    nms_threshold_  = static_cast<float>(manifest.number("postprocessing.nms_thres", 0.0, 1.0));
    also_turned_    = manifest.integer("postprocessing.also_turned", 0, 1) == 1;
    input_size_     = static_cast<std::int32_t>(input[2]);
    person_class_   = personClass;

    Ort::AllocatorWithDefaultOptions allocator{};
    input_name_  = session->GetInputNameAllocated(0, allocator).get();
    output_name_ = session->GetOutputNameAllocated(0, allocator).get();
    session_     = std::move(session);
}

Detections Detector::detect(cv::Mat const& bgr)
{
    last_run_failed_ = false;
    if (!isLoaded() || bgr.empty())
    {
        return {};
    }

    Side const side{chooseSide()};
    Detections found{};
    look(turned(bgr, side), found);
    bool isSure{false};
    for (Detection& person : found)
    {
        person = movedBox(person, [&](cv::Point2f const& corner) {
            return turnedBack(corner, bgr.size(), side);
        });
        person.doubtful = person.score < sure_threshold_;
        isSure          = isSure || !person.doubtful;
    }
    if (isSure)
    {
        good_side_     = side;
        has_good_side_ = true;
    }
    else if (side == good_side_)
    {
        has_good_side_ = false;
    }
    return nonMaxSuppression(std::move(found), nms_threshold_);
}

Side Detector::chooseSide()
{
    if (!also_turned_)
    {
        return Side::Upright;
    }
    ++pictures_;
    if (has_good_side_ && pictures_ % kOtherSideEvery != 0U)
    {
        return good_side_;
    }
    Side side{};
    do
    {
        side = kRound[next_side_++ % kRound.size()];
    } while (has_good_side_ && side == good_side_);
    return side;
}

void Detector::look(cv::Mat const& bgr, Detections& found)
{
    // Scale the picture into the upper left corner and fill the rest.
    float const scale{static_cast<float>(input_size_) /
                      static_cast<float>(std::max(bgr.cols, bgr.rows))};
    cv::Size const size{std::max(1, static_cast<int>(static_cast<float>(bgr.cols) * scale)),
                        std::max(1, static_cast<int>(static_cast<float>(bgr.rows) * scale))};
    cv::Mat picture(input_size_, input_size_, CV_8UC3, cv::Scalar::all(kPadding));
    cv::resize(bgr, picture(cv::Rect{cv::Point{}, size}), size);

    // The model takes the plain pixel values, blue first, one plane per colour.
    picture.convertTo(picture, CV_32FC3);
    std::vector<float> pixels{toPlanes(picture)};
    std::array<std::int64_t, 4> const inputShape{1, 3, input_size_, input_size_};
    Ort::MemoryInfo const memory{Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault)};
    Ort::Value const input{Ort::Value::CreateTensor<float>(memory,
                                                           pixels.data(),
                                                           pixels.size(),
                                                           inputShape.data(),
                                                           inputShape.size())};
    char const* const inputName{input_name_.c_str()};
    char const* const outputName{output_name_.c_str()};
    std::vector<Ort::Value> outputs{};
    try
    {
        outputs = session_->Run(Ort::RunOptions{nullptr}, &inputName, &input, 1, &outputName, 1);
    }
    catch (Ort::Exception const& error)
    {
        std::cerr << "[Detector] Inference failed: " << error.what() << std::endl;
        last_run_failed_ = true;
        return;
    }

    std::vector<std::int64_t> const shape{outputs.front().GetTensorTypeAndShapeInfo().GetShape()};
    if (shape.size() != 3U || shape[1] != cellCount(input_size_) ||
        shape[2] <= kBoxValues + person_class_)
    {
        last_run_failed_ = true;
        return;
    }

    // Positions are relative to the cell; sizes are logarithms.
    float const right{static_cast<float>(bgr.cols)};
    float const bottom{static_cast<float>(bgr.rows)};
    float const* values{outputs.front().GetTensorData<float>()};
    for (std::int32_t const cell : kCellSizes)
    {
        float const cellSize{static_cast<float>(cell)};
        for (std::int32_t row{0}; row < input_size_ / cell; ++row)
        {
            for (std::int32_t column{0}; column < input_size_ / cell; ++column)
            {
                float const score{values[4] * values[kBoxValues + person_class_]};
                if (score >= conf_threshold_)
                {
                    float const x{(values[0] + static_cast<float>(column)) * cellSize};
                    float const y{(values[1] + static_cast<float>(row)) * cellSize};
                    float const halfWidth{std::exp(values[2]) * cellSize * 0.5F};
                    float const halfHeight{std::exp(values[3]) * cellSize * 0.5F};
                    found.push_back({std::clamp((x - halfWidth) / scale, 0.0F, right),
                                     std::clamp((y - halfHeight) / scale, 0.0F, bottom),
                                     std::clamp((x + halfWidth) / scale, 0.0F, right),
                                     std::clamp((y + halfHeight) / scale, 0.0F, bottom),
                                     score});
                }
                values += shape[2];
            }
        }
    }
}

}  // namespace Core
}  // namespace ZoneGuardAI
