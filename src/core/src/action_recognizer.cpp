#include "core/action_recognizer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iostream>
#include <limits>
#include <utility>

#include "core/session.h"

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
constexpr float kScaleEpsilon{1e-6F};
}  // namespace

ActionRecognizer::ActionRecognizer() : env_(ORT_LOGGING_LEVEL_WARNING, "zoneguard-action")
{
    // More threads barely help one person. The pipeline runs several people at
    // the same time instead, see docs/speed.md.
    session_options_.SetIntraOpNumThreads(2);
    // The detector, pose and action models each own a separate ONNX Runtime
    // thread pool. By default those pools spin-wait when idle, so while one
    // model runs the other two pools busy-loop and steal CPU cores. Disabling
    // spinning makes idle pools sleep, which removes the cross-session
    // contention that otherwise inflates each stage's latency.
    session_options_.AddConfigEntry("session.intra_op.allow_spinning", "0");
    session_options_.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
}

ActionRecognizer::~ActionRecognizer() = default;

void ActionRecognizer::load(std::string const& onnxPath)
{
    session_.reset();
    Manifest const manifest{onnxPath};
    auto session = openModel(env_, onnxPath, session_options_, manifest);

    auto const joints = static_cast<std::int64_t>(kJointsPerPose);
    Manifest::Shape const points{manifest.inputShape(0)};
    if (!sameShape(points, {1, 3, -1, joints}) || points[2] < 2)
    {
        manifest.fail("must describe poses of " + std::to_string(joints) +
                      " joints as first input, not " + describe(points));
    }
    Manifest::Shape const motion{manifest.inputShape(1)};
    if (!sameShape(motion, {1, 2, points[2] - 1, joints}))
    {
        manifest.fail("must describe the movement between the poses as second input, not " +
                      describe(motion));
    }

    std::vector<std::string> names{manifest.texts("class_names")};
    Manifest::Shape const output{manifest.outputShape(0)};
    if (!sameShape(output, {1, static_cast<std::int64_t>(names.size())}))
    {
        manifest.fail("has " + std::to_string(names.size()) +
                      " class names, but the model has the output " + describe(output));
    }
    // The first fall class means falling, the others lying on the ground.
    std::vector<ActionKind> kinds(names.size(), ActionKind::Other);
    ActionKind kind{ActionKind::Fall};
    for (std::string const& fallClass : manifest.texts("fall_classes"))
    {
        auto const found = std::find(names.begin(), names.end(), fallClass);
        if (found == names.end())
        {
            manifest.fail("has the fall class \"" + fallClass + "\", which is not a class name");
        }
        kinds[static_cast<std::size_t>(found - names.begin())] = kind;
        kind = ActionKind::Lying;
    }
    if (kind == ActionKind::Fall)
    {
        manifest.fail("needs at least one fall class");
    }

    time_steps_  = static_cast<std::int32_t>(points[2]);
    num_nodes_   = static_cast<std::int32_t>(joints);
    class_names_ = std::move(names);
    class_kinds_ = std::move(kinds);

    Ort::AllocatorWithDefaultOptions allocator{};
    points_input_name_ = session->GetInputNameAllocated(0, allocator).get();
    motion_input_name_ = session->GetInputNameAllocated(1, allocator).get();
    output_name_       = session->GetOutputNameAllocated(0, allocator).get();
    session_           = std::move(session);
}

ActionRecognizer::Result ActionRecognizer::predict(std::deque<Pose> const& keypointsList,
                                                   cv::Size imageSize) const
{
    Result result{};
    if (session_ == nullptr)
    {
        return result;
    }
    if (static_cast<std::int32_t>(keypointsList.size()) != time_steps_)
    {
        return result;
    }
    if (imageSize.width <= 0 || imageSize.height <= 0)
    {
        return result;
    }

    std::int32_t const timeSteps{time_steps_};
    std::int32_t const numNodes{num_nodes_};
    auto const t{static_cast<std::size_t>(timeSteps)};
    auto const v{static_cast<std::size_t>(numNodes)};

    // Points stream, layout N,C,T,V with C = (x, y, score). Normalize by frame
    // size, then scale each pose to [-1, 1] (matching pose_utils.scale_pose).
    std::vector<float> points(3U * t * v, 0.0F);
    auto const pointAt =
        [&points, t, v](std::size_t channel, std::size_t frame, std::size_t node) -> float& {
        return points[channel * t * v + frame * v + node];
    };

    float const width{static_cast<float>(imageSize.width)};
    float const height{static_cast<float>(imageSize.height)};

    for (std::size_t frame{0}; frame < t; ++frame)
    {
        Pose const& pose{keypointsList[frame]};
        if (static_cast<std::int32_t>(pose.keypoints.size()) < numNodes)
        {
            return result;
        }

        float minX{std::numeric_limits<float>::max()};
        float minY{std::numeric_limits<float>::max()};
        float maxX{std::numeric_limits<float>::lowest()};
        float maxY{std::numeric_limits<float>::lowest()};

        for (std::size_t node{0}; node < v; ++node)
        {
            PoseKeypoint const& keypoint{pose.keypoints[node]};
            float const normX{keypoint.x / width};
            float const normY{keypoint.y / height};
            pointAt(0U, frame, node) = normX;
            pointAt(1U, frame, node) = normY;
            pointAt(2U, frame, node) = keypoint.score;

            minX = std::min(minX, normX);
            minY = std::min(minY, normY);
            maxX = std::max(maxX, normX);
            maxY = std::max(maxY, normY);
        }

        float const rangeX{std::max(maxX - minX, kScaleEpsilon)};
        float const rangeY{std::max(maxY - minY, kScaleEpsilon)};
        for (std::size_t node{0}; node < v; ++node)
        {
            pointAt(0U, frame, node) = ((pointAt(0U, frame, node) - minX) / rangeX) * 2.0F - 1.0F;
            pointAt(1U, frame, node) = ((pointAt(1U, frame, node) - minY) / rangeY) * 2.0F - 1.0F;
        }
    }

    // Motion stream, layout N,C,T-1,V with C = (dx, dy): consecutive-frame
    // deltas of the scaled (x, y) coordinates.
    std::size_t const motionSteps{t - 1U};
    std::vector<float> motion(2U * motionSteps * v, 0.0F);
    for (std::size_t channel{0}; channel < 2U; ++channel)
    {
        for (std::size_t frame{0}; frame < motionSteps; ++frame)
        {
            for (std::size_t node{0}; node < v; ++node)
            {
                float const next{pointAt(channel, frame + 1U, node)};
                float const curr{pointAt(channel, frame, node)};
                motion[channel * motionSteps * v + frame * v + node] = next - curr;
            }
        }
    }

    std::array<std::int64_t, 4> const pointsShape{1,
                                                  3,
                                                  static_cast<std::int64_t>(timeSteps),
                                                  static_cast<std::int64_t>(numNodes)};
    std::array<std::int64_t, 4> const motionShape{1,
                                                  2,
                                                  static_cast<std::int64_t>(motionSteps),
                                                  static_cast<std::int64_t>(numNodes)};

    Ort::MemoryInfo memoryInfo{Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault)};
    std::array<Ort::Value, 2> inputTensors{Ort::Value::CreateTensor<float>(memoryInfo,
                                                                           points.data(),
                                                                           points.size(),
                                                                           pointsShape.data(),
                                                                           pointsShape.size()),
                                           Ort::Value::CreateTensor<float>(memoryInfo,
                                                                           motion.data(),
                                                                           motion.size(),
                                                                           motionShape.data(),
                                                                           motionShape.size())};

    char const* const inputNames[]{points_input_name_.c_str(), motion_input_name_.c_str()};
    char const* const outputNames[]{output_name_.c_str()};

    std::vector<Ort::Value> outputs{};
    try
    {
        outputs = session_->Run(Ort::RunOptions{nullptr},
                                inputNames,
                                inputTensors.data(),
                                inputTensors.size(),
                                outputNames,
                                1);
    }
    catch (Ort::Exception const& error)
    {
        std::cerr << "[ActionRecognizer] Inference failed: " << error.what() << std::endl;
        result.failed = true;
        return result;
    }

    if (outputs.empty())
    {
        result.failed = true;
        return result;
    }

    std::vector<std::int64_t> const outputShape{
        outputs.front().GetTensorTypeAndShapeInfo().GetShape()};
    std::int64_t classCount{0};
    for (std::int64_t const dim : outputShape)
    {
        classCount = std::max<std::int64_t>(classCount, dim);
    }
    // `load` cannot check a model that leaves this size open.
    if (classCount != static_cast<std::int64_t>(class_names_.size()))
    {
        result.failed = true;
        return result;
    }

    float const* const scores{outputs.front().GetTensorData<float>()};
    std::int64_t bestIndex{0};
    float bestScore{scores[0]};
    for (std::int64_t i{1}; i < classCount; ++i)
    {
        if (scores[i] > bestScore)
        {
            bestScore = scores[i];
            bestIndex = i;
        }
    }

    result.classIndex = static_cast<std::int32_t>(bestIndex);
    result.confidence = bestScore;
    result.name       = class_names_[static_cast<std::size_t>(bestIndex)];
    result.kind       = class_kinds_[static_cast<std::size_t>(bestIndex)];
    result.valid      = true;
    return result;
}

}  // namespace Core
}  // namespace ZoneGuardAI
