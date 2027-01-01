#include "core/pose_estimator.h"

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <utility>

#include "core/planes.h"
#include "core/session.h"
#include "core/turned.h"

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
constexpr std::size_t kJointsFromModel{kJointsPerPose - 1U};  // all but the neck

// Space around a person, as during the training of the model.
constexpr float kCropScale{1.25F};

// Average and spread of each colour in the training pictures; blue, green, red.
cv::Scalar const kMean{103.53, 116.28, 123.675};
cv::Scalar const kSpread{57.375, 57.12, 58.395};

// With a lower average certainty, a person is looked at from other sides too.
constexpr float kUnclearScore{0.3F};

struct Peak
{
    float place{0.0F};  // 0 to 1
    float score{0.0F};
};

Peak findPeak(float const* scores, std::int64_t count)
{
    float const* const best{std::max_element(scores, scores + count)};
    return {static_cast<float>(best - scores) / static_cast<float>(count), *best};
}

// The part of the picture to look at: the person in the middle, not distorted. It may
// reach over the edge of the picture.
cv::Rect2f cropAround(Detection const& person, cv::Size const& inputSize)
{
    float const aspect{static_cast<float>(inputSize.width) / static_cast<float>(inputSize.height)};
    float const height{std::max({person.height(), person.width() / aspect, 1.0F}) * kCropScale};
    float const width{height * aspect};
    return {(person.x1 + person.x2 - width) * 0.5F,
            (person.y1 + person.y2 - height) * 0.5F,
            width,
            height};
}
}  // namespace

PoseEstimator::PoseEstimator() : env_(ORT_LOGGING_LEVEL_WARNING, "zoneguard-pose")
{
    // 0 lets ONNX Runtime use all available CPU cores for intra-op parallelism.
    session_options_.SetIntraOpNumThreads(0);
    // The detector and the pose model each have their own threads. By default idle threads
    // keep checking for work, which slows down the other model, so let them sleep.
    session_options_.AddConfigEntry("session.intra_op.allow_spinning", "0");
    session_options_.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
}

PoseEstimator::~PoseEstimator() = default;

void PoseEstimator::load(std::string const& onnxPath)
{
    session_.reset();
    Manifest const manifest{onnxPath};
    auto session = openModel(env_, onnxPath, session_options_, manifest);

    Manifest::Shape const input{manifest.inputShape(0)};
    if (!sameShape(input, {-1, 3, -1, -1}) || input[2] < 32 || input[3] < 32)
    {
        manifest.fail("must describe pictures of people as input, not " + describe(input));
    }
    Manifest::Shape const across{manifest.outputShape(0)};
    Manifest::Shape const down{manifest.outputShape(1)};
    if (!sameShape(across, {-1, -1, -1}) || across[1] < 1 || across[2] < input[3] ||
        !sameShape(down, {-1, across[1], -1}) || down[2] < input[2])
    {
        manifest.fail("must describe the joints of an RTMPose model as outputs, not " +
                      describe(across) + " and " + describe(down));
    }
    // The joints that `FallRules` knows. The neck is added to them later.
    std::vector<std::int32_t> const joints{manifest.integers("postprocessing.keep_joints")};
    if (joints.size() != kJointsFromModel)
    {
        manifest.fail("must keep " + std::to_string(kJointsFromModel) + " joints, not " +
                      std::to_string(joints.size()));
    }
    for (std::int32_t const joint : joints)
    {
        if (joint < 0 || joint >= across[1])
        {
            manifest.fail("keeps joint " + std::to_string(joint) + ", but the model has " +
                          std::to_string(across[1]));
        }
    }
    min_person_score_ =
        static_cast<float>(manifest.number("postprocessing.min_person_score", 0.0, 1.0));
    input_size_  = {static_cast<int>(input[3]), static_cast<int>(input[2])};
    joint_count_ = across[1];
    keep_joints_ = joints;

    Ort::AllocatorWithDefaultOptions allocator{};
    input_name_ = session->GetInputNameAllocated(0, allocator).get();
    for (std::size_t i{0U}; i < output_names_.size(); ++i)
    {
        output_names_[i] = session->GetOutputNameAllocated(i, allocator).get();
    }
    session_ = std::move(session);
}

Poses PoseEstimator::estimate(cv::Mat const& bgr, Detections const& detections)
{
    last_run_failed_ = false;
    Poses poses{look(bgr, detections)};

    std::vector<std::size_t> unclear{};
    for (std::size_t i{0U}; i < poses.size(); ++i)
    {
        // Most doubtful finds are no people, so they are not worth the time.
        if (poses[i].meanScore < kUnclearScore && !detections[i].doubtful)
        {
            unclear.push_back(i);
        }
    }
    for (Side const side : {Side::Clockwise, Side::Counterclockwise})
    {
        if (unclear.empty() || last_run_failed_)
        {
            break;
        }
        Detections people{};
        for (std::size_t const i : unclear)
        {
            people.push_back(movedBox(detections[i], [&](cv::Point2f const& corner) {
                return turned(corner, bgr.size(), side);
            }));
        }
        Poses const others{look(turned(bgr, side), people)};
        for (std::size_t i{0U}; i < others.size(); ++i)
        {
            Pose& best{poses[unclear[i]]};
            if (others[i].meanScore <= best.meanScore)
            {
                continue;
            }
            best = others[i];
            for (PoseKeypoint& joint : best.keypoints)
            {
                cv::Point2f const place{turnedBack({joint.x, joint.y}, bgr.size(), side)};
                joint.x = place.x;
                joint.y = place.y;
            }
        }
    }
    return poses;
}

Poses PoseEstimator::look(cv::Mat const& bgr, Detections const& detections)
{
    Poses poses(detections.size());
    if (!isLoaded() || bgr.empty() || detections.empty())
    {
        return poses;
    }

    std::vector<cv::Rect2f> crops{};
    std::vector<float> pixels{};
    for (Detection const& person : detections)
    {
        cv::Rect2f const crop{cropAround(person, input_size_)};
        crops.push_back(crop);

        float const scale{static_cast<float>(input_size_.width) / crop.width};
        cv::Matx23f const placement{scale, 0.0F, -crop.x * scale, 0.0F, scale, -crop.y * scale};
        cv::Mat picture{};
        cv::warpAffine(bgr, picture, placement, input_size_);

        picture.convertTo(picture, CV_32FC3);
        cv::subtract(picture, kMean, picture);
        cv::divide(picture, kSpread, picture);
        cv::cvtColor(picture, picture, cv::COLOR_BGR2RGB);
        std::vector<float> const planes{toPlanes(picture)};
        pixels.insert(pixels.end(), planes.begin(), planes.end());
    }

    auto const people = static_cast<std::int64_t>(crops.size());
    std::array<std::int64_t, 4> const inputShape{people, 3, input_size_.height, input_size_.width};
    Ort::MemoryInfo const memory{Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault)};
    Ort::Value const input{Ort::Value::CreateTensor<float>(
        memory, pixels.data(), pixels.size(), inputShape.data(), inputShape.size())};
    char const* const inputName{input_name_.c_str()};
    std::array<char const*, 2> const outputNames{output_names_[0].c_str(),
                                                 output_names_[1].c_str()};
    std::vector<Ort::Value> outputs{};
    try
    {
        outputs = session_->Run(Ort::RunOptions{nullptr},
                                &inputName,
                                &input,
                                1,
                                outputNames.data(),
                                outputNames.size());
    }
    catch (Ort::Exception const& error)
    {
        std::cerr << "[PoseEstimator] Inference failed: " << error.what() << std::endl;
        last_run_failed_ = true;
        return poses;
    }

    std::vector<std::int64_t> const across{outputs[0].GetTensorTypeAndShapeInfo().GetShape()};
    std::vector<std::int64_t> const down{outputs[1].GetTensorTypeAndShapeInfo().GetShape()};
    if (across.size() != 3U || down.size() != 3U || across[0] != people || down[0] != people ||
        across[1] != joint_count_ || down[1] != joint_count_ || across[2] < 1 || down[2] < 1)
    {
        last_run_failed_ = true;
        return poses;
    }

    for (std::size_t i{0U}; i < crops.size(); ++i)
    {
        cv::Rect2f const& crop{crops[i]};
        PoseKeypoints& joints{poses[i].keypoints};
        float sum{0.0F};
        for (std::int32_t const joint : keep_joints_)
        {
            std::int64_t const row{static_cast<std::int64_t>(i) * joint_count_ + joint};
            Peak const x{findPeak(outputs[0].GetTensorData<float>() + row * across[2], across[2])};
            Peak const y{findPeak(outputs[1].GetTensorData<float>() + row * down[2], down[2])};
            float const score{std::min(x.score, y.score)};
            joints.push_back(score > 0.0F ? PoseKeypoint{crop.x + x.place * crop.width,
                                                         crop.y + y.place * crop.height,
                                                         score}
                                          : PoseKeypoint{});
            sum += joints.back().score;
        }
        poses[i].meanScore = sum / static_cast<float>(joints.size());

        PoseKeypoint const left{joints[1]};
        PoseKeypoint const right{joints[2]};
        joints.push_back({(left.x + right.x) * 0.5F,
                          (left.y + right.y) * 0.5F,
                          (left.score + right.score) * 0.5F});
    }
    return poses;
}

}  // namespace Core
}  // namespace ZoneGuardAI
